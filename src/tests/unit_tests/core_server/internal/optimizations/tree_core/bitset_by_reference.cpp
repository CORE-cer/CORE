// Backlog item 35 (EngineSwitches::bitset_by_reference) on the baseline, which
// needs no Z3: PredicateEvaluator::evaluate() fills one buffer per evaluator,
// reused from event to event, and must give exactly the original bitsets,
// alone and combined with the folded type checks (item 18). The minterm-tree
// side (a leaf handed over as it is) is tested in
// minterm_tree/minterm_tree_ref.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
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

}  // namespace

TEST_CASE("The baseline's bitset by reference gives the original bitsets",
          "[Optimizations][Ref]") {
  const std::vector<std::string> filters = {
    "X[Integer1 > 5] AND Y[Integer2 < 3]",
    "X[Integer1 > 5 OR Integer2 = 1]",
    "X[Double1 > 2.5]",
  };
  for (const std::string& filter : filters) {
    for (bool fold : {false, true}) {
      for (bool by_reference : {false, true}) {
        INFO("filter: " << filter << ", fold: " << fold << ", ref: " << by_reference);
        CompiledFilter compiled(filter);
        Evaluation::PredicateEvaluator original(std::move(compiled.predicates));
        Evaluation::EngineSwitches switches;
        switches.fold_type_checks = fold;
        switches.bitset_by_reference = by_reference;
        Evaluation::PredicateEvaluator improved(
          original.predicates,
          PredicateEvaluationStrategy::Default,
          AtomOrderingStrategy::AsDiscovered,
          StringEqualityStrategy::Opaque,
          TreeLayoutStrategy::PointerDirectEval,
          OpaqueAtomMergingStrategy::Off,
          Evaluation::EvaluationContext{switches,
                                        compiled.query_catalog().relevant_event_types()});
        // Events of both types, interleaved, through the same evaluator: the
        // reused buffer must never carry a bit over from the previous event.
        for (Types::EventWrapper& event : sample_events()) {
          const Bitset& by_ref = improved.evaluate(event);
          REQUIRE(by_ref == original(event));
          // The baseline has nothing precomputed to hand out: the answer is
          // always its own buffer.
          REQUIRE(&by_ref == &improved.scratch);
        }
      }
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
