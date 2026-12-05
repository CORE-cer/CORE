// Backlog item 8 (EngineSwitches::specialize_weak_attributes), and item 55
// (EngineSwitches::inline_literal_comparisons, tag [Lit]), which refines its
// copies, the parts that need no Z3, so they also run in the default build:
//   * specialize_for, on predicates and expressions: the copy made for one
//     event type must give exactly the original's answer on every event of that
//     type, admit the same types, and really read the attribute by position;
//   * the baseline's per-type plans built from those copies, alone and combined
//     with the other switches;
//   * with literal comparisons inlined, which comparisons become a
//     CompareWithConstant (printed "Event[pos] op value"; a CompareMathExprs
//     reading by position prints "Attribute[pos]op value"), and that those
//     copies answer like the original too.
// The original predicates (resolving their attributes by name per event) are
// the ground truth. The minterm-tree side is in minterm_tree/minterm_tree_weak.cpp.
//
// Event types of the default fixture (see ceql_fixture.hpp):
//   0 = event1: String, Integer1 (pos 1), Integer2 (pos 2), Double1, Double2
//   1 = event2: Integer1 (pos 0), Integer2 (pos 1)

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core_server/internal/coordination/catalog.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/math_expr.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/non_strongly_typed_attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/predicate_evaluator.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/catalog/attribute_info.hpp"
#include "shared/datatypes/catalog/datatypes.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

constexpr Types::UniqueEventTypeId kEvent1 = 0;
constexpr Types::UniqueEventTypeId kEvent2 = 1;

// Events of both fixture types, with values around every threshold used below,
// zeros (divisors) and special doubles.
std::vector<Types::EventWrapper> sample_events() {
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  const std::vector<double> doubles = {-2.5, 0.0, 2.0, 2.5, 3.0, kInf, kNaN};
  std::vector<Types::EventWrapper> events;
  size_t next_double = 0;
  for (int64_t i : {-3, 0, 2, 5, 6, 12}) {
    for (int64_t j : {-1, 0, 1, 3, 7}) {
      const double d1 = doubles[next_double++ % doubles.size()];
      const double d2 = doubles[(next_double * 3) % doubles.size()];
      events.push_back(make_event_type_1(j == 1 ? "a12" : "b5", i, j, d1, d2));
      events.push_back(make_event_type_2(i, j));
    }
  }
  return events;
}

// Two event types that store the same attribute name at another position
// (Count) or as another type (Value: an int in event1, a double in event2).
void declare_mixed_types(Catalog& catalog) {
  std::vector<Types::AttributeInfo> first;
  first.emplace_back("Value", Types::ValueTypes::INT64);
  first.emplace_back("Flag", Types::ValueTypes::BOOL);
  first.emplace_back("When", Types::ValueTypes::DATE);
  first.emplace_back("Text", Types::ValueTypes::STRING_VIEW);
  first.emplace_back("Count", Types::ValueTypes::INT64);
  std::vector<Types::AttributeInfo> second;
  second.emplace_back("Value", Types::ValueTypes::DOUBLE);
  second.emplace_back("Count", Types::ValueTypes::INT64);
  Types::StreamInfo stream_info = catalog.add_stream_type(
    {"S", {{"event1", std::move(first)}, {"event2", std::move(second)}}});
  (void)stream_info;  // add_stream_type is [[nodiscard]]; only the side effect matters
}

Types::EventWrapper
mixed_event_1(int64_t value, bool flag, const char* text, int64_t count) {
  return Types::EventWrapper(std::make_shared<Types::Event>(
    kEvent1,
    std::vector<std::shared_ptr<Types::Value>>{std::make_shared<Types::IntValue>(value),
                                               std::make_shared<Types::BoolValue>(flag),
                                               std::make_shared<Types::DateValue>(
                                                 std::time_t{1000 + value}),
                                               std::make_shared<Types::StringValue>(text),
                                               std::make_shared<Types::IntValue>(count)}));
}

Types::EventWrapper mixed_event_2(double value, int64_t count) {
  return Types::EventWrapper(std::make_shared<Types::Event>(
    kEvent2,
    std::vector<std::shared_ptr<Types::Value>>{std::make_shared<Types::DoubleValue>(value),
                                               std::make_shared<Types::IntValue>(count)}));
}

std::vector<Types::EventWrapper> mixed_events() {
  std::vector<Types::EventWrapper> events;
  for (int64_t value : {0, 4, 5, 6, 7}) {
    for (int64_t count : {0, 1, 2, 3}) {
      events.push_back(mixed_event_1(value, count % 2 == 1, "ab", count));
      events.push_back(mixed_event_2(static_cast<double>(value) + 0.5, count));
    }
  }
  return events;
}

// Requires every filter predicate's copy for every event type to answer like
// the original. Returns how many of the answers were true, so a caller can
// check that the events exercise both outcomes.
struct Outcomes {
  size_t held = 0;
  size_t failed = 0;
};

Outcomes require_copies_agree(CompiledFilter& compiled,
                              std::vector<Types::EventWrapper> events,
                              const CEA::SpecializeOptions& options = {}) {
  Outcomes outcomes;
  for (CEA::PhysicalPredicate* predicate : compiled.filter_predicates()) {
    for (Types::UniqueEventTypeId type : {kEvent1, kEvent2}) {
      INFO("predicate: " << predicate->to_string() << ", event type " << type);
      auto copy = predicate->specialize_for(type, options);
      REQUIRE(copy != nullptr);
      REQUIRE(copy->admissible_event_types == predicate->admissible_event_types);
      REQUIRE(copy->admits_any_event_type == predicate->admits_any_event_type);
      const bool admitted = predicate->admits_any_event_type
                            || predicate->admissible_event_types.contains(type);
      for (Types::EventWrapper& event : events) {
        if (event.get_unique_event_type_id() != type) continue;
        const bool expected = (*predicate)(event);
        REQUIRE((*copy)(event) == expected);
        // eval() only where it makes sense: it reads the attributes unchecked.
        if (admitted) REQUIRE(copy->eval(event) == predicate->eval(event));
        (expected ? outcomes.held : outcomes.failed)++;
      }
    }
  }
  return outcomes;
}

}  // namespace

// Every filter of the first test case below, in which each comparison
// operator appears with a literal on either side, over integers and doubles
// (NaN and infinity among the events), and string (in)equality.
const std::vector<std::string>& specialized_filters() {
  static const std::vector<std::string> filters = {
    "X[Integer1 > 5]",
    "X[Integer1 >= 5]",
    "X[Integer1 < 5]",
    "X[Integer1 <= 5]",
    "X[Integer1 = 5]",
    "X[Integer1 != 5]",
    "X[5 > Integer1]",
    "X[Integer1 = Integer2]",
    "X[Double1 > 2.5]",
    "X[Double1 = Double2]",
    "X[Integer1 > Double1]",              // the int is converted to double
    "X[Integer1 + Integer2 * 2 > 6]",     // int arithmetic
    "X[Integer1 - Integer2 < 3]",         //
    "X[Double1 + Integer1 * 2 > 6.5]",    // double arithmetic
    "X[Integer1 / 2 = 2]",                // int division truncates
    "X[Integer1 / 2 > Double1]",          // double division does not
    "X[Integer1 % 3 = 0]",                //
    "X[Integer1 IN RANGE (2, 6)]",        //
    "X[Double1 IN RANGE (0.5, 2.5)]",     //
    "X[String = 'a12']",                  //
    "X[String != 'a12']",                 //
    "X[String LIKE 'a.*']",               //
    "X[Integer1 LIKE '1.*']",             // LIKE reads the int as text
    "X[NOT(Integer1 > 5)]",               //
    "X[Integer1 > 2 AND Integer2 < 3]",   //
    "X[Integer1 > 2 AND Double1 < 3.0]",  // only event1 has Double1
    "X[Integer1 > 5 OR Integer2 = 1]",    // admits any event type
    "X[Integer1 > 5 OR Double1 < 2.5]",   // one branch exists in event1 only
    "X[NOT(Integer1 > 5 OR Integer2 = 1)]",
    "X[NOT(Integer1 > 5 AND Double1 < 2.5)]",
    "X[(Integer1 > 5 OR Integer2 = 1) AND Integer1 < 12]",
    "X[Integer1 > 5] AND Y[Integer2 < 3]",
    // Literal on the left: inlined comparisons mirror the operator.
    "X[5 >= Integer1]",
    "X[5 < Integer1]",
    "X[5 <= Integer1]",
    "X[5 = Integer1]",
    "X[5 != Integer1]",
    "X[2.5 < Double1]",
    "X[2.5 >= Double1]",
    "X[Double1 != 2.5]",
    "X[Double1 <= 2.5]",
    "X[Integer1 > 4.5]",  // an int read and compared as a double
    // (CEQL has no string literal on the left, nor string ordering.)
  };
  return filters;
}

TEST_CASE("A specialized copy answers like the original on every event of its type",
          "[Optimizations][Weak][Specialize][Lit]") {
  for (bool inline_literals : {false, true}) {
    for (const std::string& filter : specialized_filters()) {
      INFO("filter: " << filter << ", literal comparisons inlined: " << inline_literals);
      CompiledFilter compiled(filter);
      const Outcomes outcomes = require_copies_agree(
        compiled, sample_events(), {.literal_comparisons = inline_literals});
      // Both outcomes, or the comparison above would prove little.
      REQUIRE(outcomes.held > 0);
      REQUIRE(outcomes.failed > 0);
    }
  }
}

TEST_CASE("A guarded division keeps its short-circuit in the specialized copy",
          "[Optimizations][Weak][Specialize]") {
  // The events include Integer2 = 0: without the short-circuit, dividing traps.
  CompiledFilter compiled("X[Integer2 != 0 AND Integer1 / Integer2 > 1]");
  const Outcomes outcomes = require_copies_agree(compiled, sample_events());
  REQUIRE(outcomes.held > 0);
  REQUIRE(outcomes.failed > 0);
}

TEST_CASE("The position is resolved for the copy's own event type",
          "[Optimizations][Weak][Specialize]") {
  CompiledFilter compiled("X[Integer1 > 5]");
  CEA::PhysicalPredicate* predicate = compiled.filter_predicates().at(0);
  // Attribute[pos] is a node read by position; a weakly typed one prints its name.
  REQUIRE(predicate->to_string() == "Integer1>5");
  REQUIRE(predicate->specialize_for(kEvent1, {})->to_string() == "Attribute[1]>5");
  REQUIRE(predicate->specialize_for(kEvent2, {})->to_string() == "Attribute[0]>5");
}

TEST_CASE("Every attribute of a compound predicate is resolved",
          "[Optimizations][Weak][Specialize]") {
  CompiledFilter compiled(
    "X[(Integer1 + Integer2 - 1 > 2 OR Integer1 IN RANGE (Integer2, 6)) "
    "AND NOT(Integer1 * 2 % 3 = Integer2 / 2) AND String LIKE 'a.*']");
  CEA::PhysicalPredicate* predicate = compiled.filter_predicates().at(0);
  auto copy = predicate->specialize_for(kEvent1, {});
  REQUIRE(copy != nullptr);
  const std::string text = copy->to_string();
  INFO(text);
  REQUIRE(text.find("Integer") == std::string::npos);
  REQUIRE(text.find("String") == std::string::npos);
  REQUIRE(text.find("Attribute[0]") != std::string::npos);
}

TEST_CASE("The stored type is resolved per event type in the specialized copy",
          "[Optimizations][Weak][Specialize][Lit]") {
  for (const char* filter : {"X[Value > 5]",
                             "X[Value / 2 = 2.5]",  // double division for both types
                             "X[Value = Count]",
                             "X[Value + Count * 2 >= 7]",
                             "X[Value IN RANGE (4.5, 6.5)]",
                             "X[Value > 5 OR Flag = 1]",
                             "X[Count % 2 = 1]",
                             "X[5.5 > Value]",     // int in event1, double in event2
                             "X[Flag = 1]",        // a bool read as a number
                             "X[Text = 'ab']"}) {  // event2 has no Text: false
    for (bool inline_literals : {false, true}) {
      INFO("filter: " << filter << ", literal comparisons inlined: " << inline_literals);
      CompiledFilter compiled(filter, declare_mixed_types);
      const Outcomes outcomes = require_copies_agree(
        compiled, mixed_events(), {.literal_comparisons = inline_literals});
      REQUIRE(outcomes.held > 0);
      REQUIRE(outcomes.failed > 0);
    }
  }
}

TEST_CASE("A weakly typed attribute specializes node by node",
          "[Optimizations][Weak][Specialize]") {
  CompiledFilter compiled("X[Count > 1]", declare_mixed_types);
  const QueryCatalog& catalog = compiled.query_catalog();

  auto require_same = [&]<typename T>(const char* name, Types::UniqueEventTypeId type) {
    INFO("attribute " << name << ", type " << type);
    // On the heap, like the engine builds it.
    auto weak = std::make_unique<CEA::NonStronglyTypedAttribute<T>>(name, catalog);
    auto copy = weak->specialize_for(type);
    REQUIRE(copy->to_string().starts_with("Attribute["));
    for (Types::EventWrapper& event : mixed_events()) {
      if (event.get_unique_event_type_id() != type) continue;
      REQUIRE(copy->eval(event) == weak->eval(event));
    }
  };
  for (Types::UniqueEventTypeId type : {kEvent1, kEvent2}) {
    require_same.operator()<int64_t>("Count", type);
    require_same.operator()<double>("Count", type);
    require_same.operator()<std::string_view>("Count", type);  // as text
    require_same.operator()<double>("Value", type);
    require_same.operator()<int64_t>("Value", type);  // a double truncated, for event2
  }
  require_same.operator()<int64_t>("Flag", kEvent1);
  require_same.operator()<double>("Flag", kEvent1);
  require_same.operator()<std::string_view>("Text", kEvent1);

  // A date is resolved too, but not evaluated here: on Linux time_t is int64_t,
  // so the engine (the original node as much as the copy) reads a DateValue as
  // an IntValue, which UBSan reports (backlog item 44).
  auto date = std::make_unique<CEA::NonStronglyTypedAttribute<std::time_t>>("When",
                                                                            catalog);
  REQUIRE(date->specialize_for(kEvent1)->to_string() == "Attribute[2]");
}

TEST_CASE("What cannot be resolved stays weakly typed, and nothing throws",
          "[Optimizations][Weak][Specialize]") {
  CompiledFilter compiled("X[Count > 1]", declare_mixed_types);
  const QueryCatalog& catalog = compiled.query_catalog();
  auto stays_weak = [&]<typename T>(const char* name, Types::UniqueEventTypeId type) {
    INFO("attribute " << name << ", type " << type);
    // On the heap, like the engine builds it.
    auto weak = std::make_unique<CEA::NonStronglyTypedAttribute<T>>(name, catalog);
    std::unique_ptr<CEA::MathExpr<T>> copy;
    REQUIRE_NOTHROW(copy = weak->specialize_for(type));
    REQUIRE(copy != nullptr);
    REQUIRE(copy->to_string() == name);  // the attribute's name, not a position
  };
  stays_weak.operator()<int64_t>("Count", 99);         // unknown event type
  stays_weak.operator()<int64_t>("Flag", kEvent2);     // event2 has no Flag
  stays_weak.operator()<int64_t>("Nothing", kEvent1);  // nor any type Nothing
  stays_weak.operator()<int64_t>("Text", kEvent1);     // text in an int expression
}

TEST_CASE("Predicates with nothing to resolve have no specialized copy",
          "[Optimizations][Weak][Specialize]") {
  CompiledFilter compiled("event1[Integer1 > 5] AND event1[String LIKE 'a.*']");
  for (const auto& predicate : compiled.predicates) {  // type checks included
    INFO(predicate->to_string());
    REQUIRE(predicate->specialize_for(kEvent1, {}) == nullptr);
    REQUIRE(predicate->specialize_for(kEvent1, {.literal_comparisons = true}) == nullptr);
  }
}

TEST_CASE("The baseline gives the original bitsets with its weak attributes specialized",
          "[Optimizations][Weak][Specialize][Lit]") {
  const std::vector<std::string> filters = {
    "X[Integer1 > 5] AND Y[Integer2 < 3]",
    "X[Integer1 > 5 OR Integer2 = 1]",
    "X[Double1 > 2.5] AND X[Integer1 / 2 > Double1]",
    "X[Integer2 != 0 AND Integer1 / Integer2 > 1]",
    "X[Integer1 > 5] AND event1[Integer1 < 9] AND event2[Integer2 = 1]",
    "X[String LIKE 'a.*'] AND X[Integer1 LIKE '1.*']",
    "X[5 < Integer1] AND X[String = 'a12'] AND X[2.5 >= Double1]",
    "X[NOT(Integer1 > 5 AND Double1 < 2.5)] OR X[Integer1 = Integer2]",
  };
  for (const std::string& filter : filters) {
    for (int combination = 0; combination < 8; combination++) {
      const bool fold = (combination & 1) != 0;
      const bool by_reference = (combination & 2) != 0;
      const bool inline_literals = (combination & 4) != 0;
      {
        INFO("filter: " << filter << ", fold: " << fold << ", ref: " << by_reference
                        << ", lit: " << inline_literals);
        CompiledFilter compiled(filter);
        Evaluation::PredicateEvaluator original(std::move(compiled.predicates));
        Evaluation::EngineSwitches switches;
        switches.fold_type_checks = fold;
        switches.bitset_by_reference = by_reference;
        switches.specialize_weak_attributes = true;
        switches.inline_literal_comparisons = inline_literals;
        Evaluation::PredicateEvaluator improved(
          original.predicates,
          PredicateEvaluationStrategy::Default,
          AtomOrderingStrategy::AsDiscovered,
          StringEqualityStrategy::Opaque,
          TreeLayoutStrategy::PointerDirectEval,
          OpaqueAtomMergingStrategy::Off,
          Evaluation::EvaluationContext{switches,
                                        compiled.query_catalog().relevant_event_types()});
        for (Types::EventWrapper& event : sample_events()) {
          const Bitset expected = original(event);
          REQUIRE(improved(event) == expected);
          REQUIRE(improved.evaluate(event) == expected);
        }
      }
    }
  }
}

TEST_CASE("On its own, specializing changes only how attributes are read",
          "[Optimizations][Weak][Specialize]") {
  // Without fold_type_checks every predicate is still evaluated, through
  // operator() (admitted-type check included), so a benchmark of this switch
  // alone measures the attribute reads and nothing else.
  CompiledFilter compiled("X[Double1 > 2.5]");  // admits event1 only
  Evaluation::PredicateEvaluator original(std::move(compiled.predicates));
  for (bool fold : {false, true}) {
    INFO("fold: " << fold);
    Evaluation::EngineSwitches switches;
    switches.specialize_weak_attributes = true;
    switches.fold_type_checks = fold;
    Evaluation::PredicateEvaluator improved(
      original.predicates,
      PredicateEvaluationStrategy::Default,
      AtomOrderingStrategy::AsDiscovered,
      StringEqualityStrategy::Opaque,
      TreeLayoutStrategy::PointerDirectEval,
      OpaqueAtomMergingStrategy::Off,
      Evaluation::EvaluationContext{switches,
                                    compiled.query_catalog().relevant_event_types()});
    const auto* plan_1 = improved.plan_for(kEvent1);
    const auto* plan_2 = improved.plan_for(kEvent2);
    REQUIRE(plan_1 != nullptr);
    REQUIRE(plan_2 != nullptr);
    REQUIRE(plan_1->gated == !fold);
    // The filter predicate is read by position for event1; event2 cannot
    // satisfy it, so there is nothing to specialize.
    REQUIRE(plan_1->owned.size() == 1);
    REQUIRE(plan_2->owned.empty());
    REQUIRE(plan_1->run.size() == (fold ? 1 : original.predicates.size()));
    REQUIRE(plan_2->run.size() == (fold ? 0 : original.predicates.size()));
    // A type the query does not receive has no plan: the original loop runs.
    REQUIRE(improved.plan_for(7) == nullptr);
  }
}

TEST_CASE("Inlined, an attribute compared with a literal is one CompareWithConstant",
          "[Optimizations][Weak][Specialize][Lit]") {
  const CEA::SpecializeOptions inline_literals{.literal_comparisons = true};
  auto copy_text = [&](const std::string& filter,
                       Types::UniqueEventTypeId type,
                       const CEA::SpecializeOptions& options) {
    CompiledFilter compiled(filter);
    return compiled.filter_predicates().at(0)->specialize_for(type, options)->to_string();
  };
  // CompareWithConstant prints "Event[pos] op value"; the position is resolved
  // per type, and a literal on the left mirrors the operator.
  REQUIRE(copy_text("X[Integer1 > 5]", kEvent1, inline_literals) == "Event[1] > 5");
  REQUIRE(copy_text("X[Integer1 > 5]", kEvent2, inline_literals) == "Event[0] > 5");
  REQUIRE(copy_text("X[5 > Integer1]", kEvent1, inline_literals) == "Event[1] < 5");
  REQUIRE(copy_text("X[5 >= Integer1]", kEvent1, inline_literals) == "Event[1] <= 5");
  REQUIRE(copy_text("X[5 = Integer1]", kEvent1, inline_literals) == "Event[1] == 5");
  REQUIRE(copy_text("X[5 != Integer1]", kEvent1, inline_literals) == "Event[1] != 5");
  REQUIRE(copy_text("X[Double1 <= 2.5]", kEvent1, inline_literals) == "Event[3] <= 2.5");
  REQUIRE(copy_text("X[String != 'a12']", kEvent1, inline_literals) == "Event[0] != a12");
  // Without the option, the copy is item 8's: a CompareMathExprs by position.
  REQUIRE(copy_text("X[Integer1 > 5]", kEvent1, {}) == "Attribute[1]>5");

  // Anything but an attribute and a literal stays a CompareMathExprs (or its
  // own class), read by position.
  for (const char* filter : {"X[Integer1 = Integer2]",
                             "X[Integer1 + 1 > 5]",
                             "X[Integer1 > Double1]",
                             "X[Integer1 IN RANGE (2, 6)]",
                             "X[String LIKE 'a.*']"}) {
    INFO("filter: " << filter);
    const std::string text = copy_text(filter, kEvent1, inline_literals);
    INFO(text);
    REQUIRE(text.find("Event[") == std::string::npos);
    REQUIRE(text.find("Attribute[") != std::string::npos);
  }

  // Predicates that combine others pass the option down to every comparison
  // (CEQL pushes the NOT into the comparisons: Integer1 <= 2 OR Integer2 >= 3).
  const std::string compound = copy_text(
    "X[NOT(Integer1 > 2 AND Integer2 < 3) OR Integer1 = 7]", kEvent1, inline_literals);
  INFO(compound);
  REQUIRE(compound.find("Event[1] <= 2") != std::string::npos);
  REQUIRE(compound.find("Event[2] >= 3") != std::string::npos);
  REQUIRE(compound.find("Event[1] == 7") != std::string::npos);
  REQUIRE(compound.find("Attribute[") == std::string::npos);
}

TEST_CASE("The baseline's plans hold the inlined comparisons",
          "[Optimizations][Weak][Specialize][Lit]") {
  CompiledFilter compiled("X[Double1 > 2.5]");  // admits event1 only
  Evaluation::PredicateEvaluator original(std::move(compiled.predicates));
  for (bool inline_literals : {false, true}) {
    INFO("literal comparisons inlined: " << inline_literals);
    Evaluation::EngineSwitches switches;
    switches.specialize_weak_attributes = true;
    switches.fold_type_checks = true;
    switches.inline_literal_comparisons = inline_literals;
    Evaluation::PredicateEvaluator improved(
      original.predicates,
      PredicateEvaluationStrategy::Default,
      AtomOrderingStrategy::AsDiscovered,
      StringEqualityStrategy::Opaque,
      TreeLayoutStrategy::PointerDirectEval,
      OpaqueAtomMergingStrategy::Off,
      Evaluation::EvaluationContext{switches,
                                    compiled.query_catalog().relevant_event_types()});
    const auto* plan = improved.plan_for(kEvent1);
    REQUIRE(plan != nullptr);
    REQUIRE(plan->owned.size() == 1);
    REQUIRE(plan->owned.at(0)->to_string()
            == (inline_literals ? "Event[3] > 2.5" : "Attribute[3]>2.500000"));
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
