// Backlog item 18 (EngineSwitches::fold_type_checks), the parts that need no Z3,
// so they also run in the default build:
//   * PhysicalPredicate::value_for_event_type, the hook that says a predicate
//     depends only on the event's type: CheckStreamTypePredicate and
//     CheckEventNamePredicate override it, and their value for a type must be
//     exactly what eval() returns for any event of that type (true OR false:
//     the check for event1's name is false for event2);
//   * the baseline's per-type plans (PredicateEvaluator::TypePlan), which start
//     each event from those folded values: the bitsets must be identical to the
//     original baseline's for every event type.
// The minterm-tree side is tested in minterm_tree/minterm_tree_fold.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/check_event_type_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/check_stream_type_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/predicate_evaluator.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

bool is_type_check(const CEA::PhysicalPredicate* predicate) {
  return dynamic_cast<const CEA::CheckEventNamePredicate*>(predicate) != nullptr
         || dynamic_cast<const CEA::CheckStreamTypePredicate*>(predicate) != nullptr;
}

// A few events of each fixture type: event1 (type 0) and event2 (type 1).
std::vector<Types::EventWrapper> sample_events() {
  std::vector<Types::EventWrapper> events;
  for (int64_t i : {0, 3, 6, 9}) {
    for (int64_t j : {0, 1, 2}) {
      events.push_back(
        make_event_type_1(j == 1 ? "a" : "b", i, j, 0.5 * static_cast<double>(i), 1.0));
      events.push_back(make_event_type_2(i, j));
    }
  }
  return events;
}

// The original baseline and a baseline built over the very same predicate
// objects with `switches` and the query's event types (the improved baseline).
struct BaselinePair {
  Evaluation::PredicateEvaluator original;
  Evaluation::PredicateEvaluator improved;

  BaselinePair(CompiledFilter& compiled, Evaluation::EngineSwitches switches)
      : original(std::move(compiled.predicates)),
        improved(original.predicates,
                 PredicateEvaluationStrategy::Default,
                 AtomOrderingStrategy::AsDiscovered,
                 StringEqualityStrategy::Opaque,
                 TreeLayoutStrategy::PointerDirectEval,
                 OpaqueAtomMergingStrategy::Off,
                 Evaluation::EvaluationContext{switches,
                                               compiled.query_catalog()
                                                 .relevant_event_types()}) {}
};

}  // namespace

TEST_CASE("The type checks' value per event type is what eval() returns for that type",
          "[Optimizations][Fold]") {
  CompiledFilter compiled("X[Integer1 > 5] AND Y[Integer2 < 3]");

  // One stream check (S) and one name check per event name the query uses
  // (event1, event2), ahead of the filter predicates.
  size_t type_checks = 0;
  bool saw_false = false;
  for (const auto& predicate : compiled.predicates) {
    if (!is_type_check(predicate.get())) {
      // A filter predicate reads attributes: never folded.
      REQUIRE(!predicate->value_for_event_type(0).has_value());
      REQUIRE(!predicate->value_for_event_type(1).has_value());
      continue;
    }
    type_checks++;
    for (Types::EventWrapper& event : sample_events()) {
      const Types::UniqueEventTypeId type = event.get_unique_event_type_id();
      // Compared as optionals: "no value" differs from both true and false.
      const std::optional<bool> value = predicate->value_for_event_type(type);
      REQUIRE(value == std::optional<bool>(predicate->eval(event)));
      saw_false = saw_false || value == std::optional<bool>(false);
    }
    // A type the query catalog does not know: eval() would throw, so no value
    // (the predicate then stays evaluated per event).
    REQUIRE(!predicate->value_for_event_type(7).has_value());
  }
  REQUIRE(type_checks == 3);
  // The name check for event1 is false for event2's type, and vice versa: a
  // folded value is a constant per type, not "true".
  REQUIRE(saw_false);
}

TEST_CASE("The baseline's per-type plans give the original baseline's bitsets",
          "[Optimizations][Fold]") {
  const std::vector<std::string> filters = {
    "X[Integer1 > 5] AND Y[Integer2 < 3]",
    "X[Integer1 > 5 AND Double1 < 2.5]",
    "X[Integer1 > 5 OR Integer2 = 1]",  // a weak OR: admits any event type
    "X[String = 'a']",                  // only event1 can satisfy it
  };
  for (const std::string& filter : filters) {
    for (bool fold : {false, true}) {
      INFO("filter: " << filter << ", fold: " << fold);
      CompiledFilter compiled(filter);
      Evaluation::EngineSwitches switches;
      switches.fold_type_checks = fold;
      BaselinePair pair(compiled, switches);
      REQUIRE((pair.improved.type_plans != nullptr) == fold);
      for (Types::EventWrapper& event : sample_events()) {
        INFO("event type " << event.get_unique_event_type_id());
        REQUIRE(pair.improved(event) == pair.original(event));
      }
    }
  }
}

TEST_CASE(
  "A per-type plan folds the type checks and keeps only what can hold for the type",
  "[Optimizations][Fold]") {
  // Bits: 0 = stream S, 1 = name event1, 2 = name event2 (the order the
  // transformer creates them in), 3 = X[Double1 > 2.5]. X is a weakly typed
  // alias, so it admits every type that has the attribute: only event1 has
  // Double1 (event2 has Integer1 too, so a filter on Integer1 would admit both).
  CompiledFilter compiled("X[Double1 > 2.5]");
  Evaluation::EngineSwitches switches;
  switches.fold_type_checks = true;
  BaselinePair pair(compiled, switches);

  for (Types::UniqueEventTypeId type :
       {Types::UniqueEventTypeId{0}, Types::UniqueEventTypeId{1}}) {
    INFO("event type " << type);
    const Evaluation::PredicateEvaluator::TypePlan* plan = pair.improved.plan_for(type);
    REQUIRE(plan != nullptr);
    // Every type check is folded: none is left to evaluate per event.
    for (const auto& [index, predicate] : plan->run) {
      REQUIRE(!is_type_check(predicate));
    }
    // The base holds each type check's value for this type.
    for (size_t i = 0; i < pair.original.predicates.size(); i++) {
      const CEA::PhysicalPredicate* predicate = pair.original.predicates[i].get();
      if (is_type_check(predicate)) {
        REQUIRE(predicate->value_for_event_type(type)
                == std::optional<bool>(plan->base.test(i)));
      } else {
        REQUIRE(!plan->base.test(i));
      }
    }
  }
  // X[Double1 > 2.5] admits event1 only: evaluated for type 0, dropped for type 1
  // (its bit stays 0, exactly what the gated operator() returns there).
  REQUIRE(pair.improved.plan_for(0)->run.size() == 1);
  REQUIRE(pair.improved.plan_for(1)->run.empty());
  // A type the query does not receive has no plan: the original loop runs.
  REQUIRE(pair.improved.plan_for(7) == nullptr);
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
