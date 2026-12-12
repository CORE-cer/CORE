// Backlog item 39: counting the baseline's tests per event (CEA::TestCounter,
// PredicateEvaluator::debug_tests). No Z3, so it also runs in the default
// build. The baseline's And stops at the first false child and its Or at the
// first true one, so the atoms it evaluates depend on the event; core_bench
// --path-diff compares that count with the minterm tree's path length.
//
// What is checked:
//   * hand cases, one per rule (And, Or, nesting, Not, an Or child that does
//     not admit the event's type, an atom repeated in another predicate);
//   * random nested AND/OR/NOT filters: the count must equal what a separate
//     interpreter of the same expression computes from the event's values,
//     and debug_tests must agree with the baseline's own bitsets (it throws
//     otherwise), with and without the engine switches.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/or_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
#include "core_server/internal/evaluation/predicate_evaluator.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

// The one predicate a single `event1[...]` filter compiles to.
CEA::PhysicalPredicate* only_filter_predicate(CompiledFilter& compiled) {
  std::vector<CEA::PhysicalPredicate*> found = compiled.filter_predicates();
  REQUIRE(found.size() == 1);
  return found.front();
}

// Tests the counter makes on `filter` for an event1 with these values.
CEA::TestCounter::Result
count_on(const std::string& filter, int64_t integer1, int64_t integer2, double double1) {
  CompiledFilter compiled(filter);
  CEA::TestCounter counter;
  counter.start_event();
  Types::EventWrapper event = make_event_type_1("a", integer1, integer2, double1, 0.0);
  return counter.count(only_filter_predicate(compiled), event, /*gated=*/true);
}

}  // namespace

TEST_CASE("The test counter stops an And at its first false child",
          "[Optimizations][BaselineTests]") {
  const std::string filter = "event1[Integer1 > 5 AND Integer2 > 5 AND Double1 > 5]";
  CEA::TestCounter::Result first_false = count_on(filter, 0, 9, 9.0);
  CHECK_FALSE(first_false.value);
  CHECK(first_false.tests == 1);
  CEA::TestCounter::Result all_true = count_on(filter, 9, 9, 9.0);
  CHECK(all_true.value);
  CHECK(all_true.tests == 3);
}

TEST_CASE("The test counter stops an Or at its first true child",
          "[Optimizations][BaselineTests]") {
  const std::string filter = "event1[Integer1 > 5 OR Integer2 > 5]";
  CEA::TestCounter::Result first_true = count_on(filter, 9, 0, 0.0);
  CHECK(first_true.value);
  CHECK(first_true.tests == 1);
  CEA::TestCounter::Result none_true = count_on(filter, 0, 0, 0.0);
  CHECK_FALSE(none_true.value);
  CHECK(none_true.tests == 2);
}

TEST_CASE("The test counter skips the rest of a nested And, not the Or around it",
          "[Optimizations][BaselineTests]") {
  // a false: b is skipped (the And stops), c is still evaluated (the Or goes on).
  CEA::TestCounter::Result result = count_on(
    "event1[(Integer1 > 5 AND Integer2 > 5) OR Double1 > 5]", 0, 9, 9.0);
  CHECK(result.value);
  CHECK(result.tests == 2);
}

TEST_CASE("The test counter goes through a Not", "[Optimizations][BaselineTests]") {
  CEA::TestCounter::Result
    result = count_on("event1[NOT (Integer1 > 5 AND Integer2 > 5)]", 0, 9, 0.0);
  CHECK(result.value);
  CHECK(result.tests == 1);
}

TEST_CASE("An Or child that does not admit the event's type costs no test",
          "[Optimizations][BaselineTests]") {
  // An Or (admitting every type) over one predicate per event type: on an
  // event2, the event1 side is false through operator() without evaluating
  // anything. A filter-level OR compiles to one predicate per side, so the Or
  // is put together here from those two.
  CompiledFilter compiled("event1[Integer1 > 5] OR event2[Integer1 > 5]");
  std::vector<CEA::PhysicalPredicate*> sides = compiled.filter_predicates();
  REQUIRE(sides.size() == 2);
  std::vector<std::unique_ptr<CEA::PhysicalPredicate>> children;
  for (auto& owned : compiled.predicates) {
    if (owned.get() == sides[0] || owned.get() == sides[1])
      children.push_back(std::move(owned));
  }
  CEA::OrPredicate either(std::move(children));
  CEA::PhysicalPredicate* predicate = &either;
  CEA::TestCounter counter;
  counter.start_event();
  Types::EventWrapper event2 = make_event_type_2(0, 0);
  CEA::TestCounter::Result on_event2 = counter.count(predicate, event2, /*gated=*/true);
  CHECK_FALSE(on_event2.value);
  CHECK(on_event2.tests == 1);
  counter.start_event();
  Types::EventWrapper event1 = make_event_type_1("a", 0, 0, 0.0, 0.0);
  CEA::TestCounter::Result on_event1 = counter.count(predicate, event1, /*gated=*/true);
  CHECK_FALSE(on_event1.value);
  CHECK(on_event1.tests == 1);
}

TEST_CASE("An atom evaluated again on the same event counts as a repeat",
          "[Optimizations][BaselineTests]") {
  // Two separately compiled copies of the same predicate: different objects,
  // equal structural keys.
  CompiledFilter first("event1[Integer1 > 5 AND Integer2 > 5]");
  CompiledFilter second("event1[Integer1 > 5 AND Integer2 > 5]");
  CompiledFilter other("event1[Integer1 > 6]");
  CEA::TestCounter counter;
  Types::EventWrapper event = make_event_type_1("a", 9, 9, 0.0, 0.0);
  counter.start_event();
  CHECK(counter.count(only_filter_predicate(first), event, true).tests == 2);
  CHECK(counter.count(only_filter_predicate(second), event, true).tests == 2);
  CHECK(counter.count(only_filter_predicate(other), event, true).tests == 1);
  CHECK(counter.repeats() == 2);
  // A new event starts from nothing.
  counter.start_event();
  Types::EventWrapper early_exit = make_event_type_1("a", 0, 9, 0.0, 0.0);
  CHECK(counter.count(only_filter_predicate(first), early_exit, true).tests == 1);
  CHECK(counter.repeats() == 0);
  CHECK(counter.count(only_filter_predicate(second), early_exit, true).tests == 1);
  CHECK(counter.repeats() == 1);
}

namespace {

// A random boolean expression over event1's attributes, kept as a tree so the
// test can compute its value and short-circuit count independently of the
// engine, and printed as CEQL for the engine.
struct Expr {
  enum class Kind { Atom, And, Or, Not } kind = Kind::Atom;
  int attribute = 0;  // Atom: 0 Integer1 > c, 1 Integer2 = c, 2 Double1 < c, 3 String = 'a'
  double constant = 0;
  std::vector<Expr> children;

  std::string ceql() const {
    switch (kind) {
      case Kind::Atom:
        switch (attribute) {
          case 0:
            return "Integer1 > " + std::to_string(static_cast<int64_t>(constant));
          case 1:
            return "Integer2 = " + std::to_string(static_cast<int64_t>(constant));
          case 2:
            return "Double1 < " + std::to_string(constant);
          default:
            return "String = 'a'";
        }
      case Kind::Not:
        return "NOT (" + children.front().ceql() + ")";
      default: {
        std::string out = "(";
        for (size_t i = 0; i < children.size(); i++) {
          if (i > 0) out += kind == Kind::And ? " AND " : " OR ";
          out += children[i].ceql();
        }
        return out + ")";
      }
    }
  }

  // The baseline's answer and short-circuit count, from the values alone.
  bool eval(const std::string& string,
            int64_t integer1,
            int64_t integer2,
            double double1,
            size_t& tests) const {
    switch (kind) {
      case Kind::Atom:
        tests++;
        switch (attribute) {
          case 0:
            return integer1 > static_cast<int64_t>(constant);
          case 1:
            return integer2 == static_cast<int64_t>(constant);
          case 2:
            return double1 < constant;
          default:
            return string == "a";
        }
      case Kind::Not:
        return !children.front().eval(string, integer1, integer2, double1, tests);
      case Kind::And:
        for (const Expr& child : children) {
          if (!child.eval(string, integer1, integer2, double1, tests)) return false;
        }
        return true;
      default:
        for (const Expr& child : children) {
          if (child.eval(string, integer1, integer2, double1, tests)) return true;
        }
        return false;
    }
  }
};

Expr random_expr(std::mt19937_64& rng, int depth) {
  std::uniform_int_distribution<int> pick(0, 99);
  Expr expr;
  if (depth == 0 || pick(rng) < 35) {
    expr.attribute = pick(rng) % 4;
    static const double kConstants[4][3] = {{2, 5, 7},
                                            {0, 1, 2},
                                            {1.0, 2.5, 4.0},
                                            {0, 0, 0}};
    expr.constant = kConstants[expr.attribute][pick(rng) % 3];
    return expr;
  }
  const int kind = pick(rng) % 5;
  if (kind == 0) {
    expr.kind = Expr::Kind::Not;
    expr.children.push_back(random_expr(rng, depth - 1));
    return expr;
  }
  expr.kind = kind % 2 == 0 ? Expr::Kind::And : Expr::Kind::Or;
  const int n = 2 + pick(rng) % 3;
  for (int i = 0; i < n; i++) expr.children.push_back(random_expr(rng, depth - 1));
  return expr;
}

}  // namespace

TEST_CASE("The counted tests equal an independent count on random nested filters",
          "[Optimizations][BaselineTests]") {
  for (uint64_t seed = 1; seed <= 60; seed++) {
    std::mt19937_64 rng(seed);
    // Two strongly typed predicates on event1 and one weakly typed (X).
    std::vector<Expr> exprs = {random_expr(rng, 3),
                               random_expr(rng, 3),
                               random_expr(rng, 3)};
    const std::string filter = "event1[" + exprs[0].ceql() + "] AND event1["
                               + exprs[1].ceql() + "] AND X[" + exprs[2].ceql() + "]";
    INFO("seed " << seed << ": " << filter);

    // The original baseline, and one with every switch over the same objects.
    CompiledFilter compiled(filter);
    Evaluation::PredicateEvaluator original(std::move(compiled.predicates));
    Evaluation::EngineSwitches all;
    all.fold_type_checks = true;
    all.bitset_by_reference = true;
    all.specialize_weak_attributes = true;
    all.inline_literal_comparisons = true;
    Evaluation::PredicateEvaluator improved(
      original.predicates,
      PredicateEvaluationStrategy::Default,
      AtomOrderingStrategy::AsDiscovered,
      StringEqualityStrategy::Opaque,
      TreeLayoutStrategy::PointerBranch,
      OpaqueAtomMergingStrategy::Off,
      Evaluation::EvaluationContext{all, compiled.query_catalog().relevant_event_types()});

    CEA::TestCounter counter;
    for (int64_t integer1 : {0, 3, 6, 9}) {
      for (int64_t integer2 : {0, 1, 2}) {
        for (const char* string : {"a", "b"}) {
          const double double1 = 0.5 * static_cast<double>(integer1);
          size_t expected = 0;
          for (const Expr& expr : exprs) {
            expr.eval(string, integer1, integer2, double1, expected);
          }
          Types::EventWrapper event = make_event_type_1(string,
                                                        integer1,
                                                        integer2,
                                                        double1,
                                                        0);
          // With fold_type_checks the event-name checks are folded away, so
          // only the filter's atoms are evaluated.
          Evaluation::PredicateEvaluator::TestCount
            with_switches = improved.debug_tests(event, counter);
          CHECK(with_switches.tests == expected);
          // Without the switches the name checks are tests too: never fewer.
          Types::EventWrapper again = make_event_type_1(string,
                                                        integer1,
                                                        integer2,
                                                        double1,
                                                        0);
          CHECK(original.debug_tests(again, counter).tests >= expected);
        }
      }
    }
    // An event2: the event1 predicates do not apply; the weak X predicate may
    // (Integer1/Integer2 exist there too). debug_tests' own check against the
    // baseline's bitset is what this exercises.
    Types::EventWrapper event2 = make_event_type_2(6, 1);
    CHECK_NOTHROW(improved.debug_tests(event2, counter));
    Types::EventWrapper event2_again = make_event_type_2(6, 1);
    CHECK_NOTHROW(original.debug_tests(event2_again, counter));
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
