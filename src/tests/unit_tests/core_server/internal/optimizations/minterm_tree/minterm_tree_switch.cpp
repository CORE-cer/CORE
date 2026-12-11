// Backlog item 37 on real trees: chains of equality tests on one attribute
// walked as one table lookup (MintermTreeEvaluator's equality_switch_min_chain,
// equality_switch.hpp). The trees come from CEQL and the original baseline is
// the ground truth (CeqlParityChecker): a switch changes which nodes the walk
// stops at, never the leaf it reaches. Alias queries (`X[...]`) only qualify
// once their comparisons are CompareWithConstant, i.e. with the engine
// switches +weak and +lit (item 55); strongly typed ones (`event1[...]`)
// always do. The Z3-free parts (the switch, the chain scan) are tested in
// tree_core/equality_switch.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using TLS = TreeLayoutStrategy;
using SCS = ShortCircuitStrategy;

constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
constexpr int64_t kMax = std::numeric_limits<int64_t>::max();

// event1 (type 0): String (pos 0), Integer1 (1), Integer2 (2), Double1 (3).
constexpr Types::UniqueEventTypeId kEvent1 = 0;

Evaluation::EngineSwitches switches(bool weak, bool lit, bool fold = false) {
  Evaluation::EngineSwitches result;
  result.specialize_weak_attributes = weak;
  result.inline_literal_comparisons = lit;
  result.fold_type_checks = fold;
  result.bitset_by_reference = fold;
  return result;
}

CeqlParityChecker checker(const std::string& filter,
                          Evaluation::EngineSwitches engine_switches,
                          size_t min_chain,
                          TLS layout = TLS::PointerBranch,
                          SCS short_circuit = SCS::Off,
                          EqualitySwitchKeys keys = EqualitySwitchKeys::All) {
  return CeqlParityChecker(filter,
                           process_catalog,
                           StringEqualityStrategy::InternedEquality,
                           OpaqueAtomMergingStrategy::StructurallyIdentical,
                           layout,
                           engine_switches,
                           short_circuit,
                           min_chain,
                           keys);
}

// event1s over the integers `ints` (as Integer1, with Integer2 cycling over
// 0..5) and the strings `strings`, and one event2 per integer.
std::vector<Types::EventWrapper>
events(const std::vector<int64_t>& ints, const std::vector<std::string>& strings) {
  std::vector<Types::EventWrapper> result;
  int64_t second = 0;
  for (int64_t i : ints) {
    for (const std::string& s : strings) {
      result.push_back(make_event_type_1(s, i, second, 0.5, 1.0));
      second = (second + 1) % 6;
    }
    // event2 (Integer1 at position 0): alias predicates on Integer1 hold for
    // it too, so its tree has the same chains.
    result.push_back(make_event_type_2(i, second));
  }
  return result;
}

const std::vector<int64_t> kInts =
  {kMin, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 13, 15, 16, 17, 255, 1000, kMax};

// Walks every event through the checker and returns the total path length
// (debug_path_length: a switch counts as one step).
size_t check_all(CeqlParityChecker& c, std::vector<Types::EventWrapper> all) {
  size_t steps = 0;
  for (Types::EventWrapper& event : all) {
    c.check(event);
    steps += c.checker.minterm.debug_path_length(event);
  }
  return steps;
}

}  // namespace

TEST_CASE("An equality ladder on one attribute is walked as one switch",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  // eq_ladder's shape: one constant per predicate, all on Integer1.
  const std::string filter =
    "X[Integer1 = 11] AND X[Integer1 = 1] AND X[Integer1 = 7] AND X[Integer1 = 16] "
    "AND X[Integer1 = 13]";
  for (SCS short_circuit : {SCS::Off, SCS::Both}) {
    for (bool fold : {false, true}) {
      INFO("short-circuit " << static_cast<int>(short_circuit) << ", fold " << fold);
      CeqlParityChecker off = checker(filter,
                                      switches(true, true, fold),
                                      0,
                                      TLS::PointerBranch,
                                      short_circuit);
      CeqlParityChecker on = checker(filter,
                                     switches(true, true, fold),
                                     2,
                                     TLS::PointerBranch,
                                     short_circuit);
      CHECK(off.checker.minterm.debug_equality_switches(kEvent1).empty());
      CHECK(on.checker.minterm.debug_equality_switches(kEvent1) == std::vector<size_t>{5});
      // Same tree, same answers; the walk stops at one node instead of up to 5.
      CHECK(on.checker.minterm.debug_leaf_count(kEvent1)
            == off.checker.minterm.debug_leaf_count(kEvent1));
      const size_t steps_off = check_all(off, events(kInts, {"a"}));
      const size_t steps_on = check_all(on, events(kInts, {"a"}));
      CHECK(steps_on < steps_off);
      // event2 has an Integer1 too, so the alias predicates give it a tree,
      // and a switch, of its own.
      CHECK(on.checker.minterm.debug_equality_switches(1) == std::vector<size_t>{5});
      CHECK(on.checker.minterm.describe().find("equality switches: 2 (10 values in all, "
                                               "largest 5, chains of at least 2)")
            != std::string::npos);
    }
  }
}

TEST_CASE("A threshold before the ladder gives a switch on each side",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  // smart_homes q1's shape: `value > 76` and three household_id equalities.
  const std::string filter =
    "X[Integer2 > 3] AND X[Integer1 = 0] AND X[Integer1 = 2] AND X[Integer1 = "
    "4]";
  CeqlParityChecker on = checker(filter, switches(true, true), 2);
  const std::vector<size_t> lengths = on.checker.minterm.debug_equality_switches(kEvent1);
  REQUIRE(!lengths.empty());
  for (size_t length : lengths) CHECK(length == 3);
  check_all(on, events(kInts, {"a"}));
}

TEST_CASE("A string equality ladder is walked as one switch",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  // stocks q5's shape: one ticker per predicate.
  const std::string filter =
    "X[String = 'AAPL'] AND X[String = 'MSFT'] AND X[String = 'GOOG'] AND "
    "X[String = 'AMZN']";
  CeqlParityChecker on = checker(filter, switches(true, true), 2);
  CHECK(on.checker.minterm.debug_equality_switches(kEvent1) == std::vector<size_t>{4});
  check_all(on,
            events({0, 1},
                   {"AAPL", "MSFT", "GOOG", "AMZN", "", "AAP", "AAPL ", "aapl", "ZZZZ"}));
}

TEST_CASE("IntegersOnly keeps the integer switches and drops the string one",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  // A ticker ladder and a household-style ladder in one query: the strings
  // are tested first (discovery order), so each of their branches carries an
  // integer chain.
  const std::string filter =
    "event1[String = 'AAPL'] AND event1[String = 'MSFT'] AND event1[String = 'GOOG'] AND "
    "event1[Integer1 = 1] AND event1[Integer1 = 2] AND event1[Integer1 = 3]";
  for (SCS short_circuit : {SCS::Off, SCS::Both}) {
    INFO("short-circuit " << static_cast<int>(short_circuit));
    CeqlParityChecker all = checker(filter,
                                    switches(false, false),
                                    2,
                                    TLS::PointerBranch,
                                    short_circuit,
                                    EqualitySwitchKeys::All);
    CeqlParityChecker ints = checker(filter,
                                     switches(false, false),
                                     2,
                                     TLS::PointerBranch,
                                     short_circuit,
                                     EqualitySwitchKeys::IntegersOnly);
    const std::vector<size_t> all_lengths = all.checker.minterm.debug_equality_switches(
      kEvent1);
    const std::vector<size_t> int_lengths = ints.checker.minterm.debug_equality_switches(
      kEvent1);
    // All: the string chain first (pre-order, it is the root), then one
    // integer chain per string branch. IntegersOnly: the same minus the first.
    REQUIRE(!int_lengths.empty());
    REQUIRE(all_lengths.size() == int_lengths.size() + 1);
    CHECK(std::vector<size_t>(all_lengths.begin() + 1, all_lengths.end()) == int_lengths);
    for (size_t length : int_lengths) CHECK(length == 3);
    // The same tree either way.
    CHECK(all.checker.minterm.debug_leaf_count(kEvent1)
          == ints.checker.minterm.debug_leaf_count(kEvent1));
    CHECK(ints.checker.minterm.describe().find("integer keys only") != std::string::npos);
    CHECK(all.checker.minterm.describe().find("integer keys only") == std::string::npos);
    const std::vector<std::string> tickers = {"AAPL", "MSFT", "GOOG", "", "AMZN", "aapl"};
    check_all(all, events(kInts, tickers));
    check_all(ints, events(kInts, tickers));
  }
}

TEST_CASE("Strongly typed equalities get switches without any engine switch",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  const std::string
    filter = "event1[Integer1 = 1] AND event1[Integer1 = 2] AND event1[Integer1 = 3]";
  CeqlParityChecker on = checker(filter, switches(false, false), 2);
  CHECK(on.checker.minterm.debug_equality_switches(kEvent1) == std::vector<size_t>{3});
  check_all(on, events(kInts, {"a"}));
}

TEST_CASE("Comparisons that are not integer or string equalities get no switch",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  SECTION("alias comparisons without +lit stay CompareMathExprs") {
    const std::string filter = "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer1 = 3]";
    for (bool weak : {false, true}) {
      CeqlParityChecker on = checker(filter, switches(weak, false), 2);
      CHECK(on.checker.minterm.debug_equality_switches(kEvent1).empty());
      CHECK(on.checker.minterm.describe().find("equality switches: 0")
            != std::string::npos);
      check_all(on, events(kInts, {"a"}));
    }
  }
  SECTION("an integer compared with a double literal is a double comparison") {
    const std::string
      filter = "X[Integer1 = 1.0] AND X[Integer1 = 2.0] AND X[Integer1 = 3.0]";
    CeqlParityChecker on = checker(filter, switches(true, true), 2);
    CHECK(on.checker.minterm.debug_equality_switches(kEvent1).empty());
    check_all(on, events(kInts, {"a"}));
  }
  SECTION("thresholds") {
    const std::string filter = "X[Integer1 > 1] AND X[Integer1 > 2] AND X[Integer1 < 0]";
    CeqlParityChecker on = checker(filter, switches(true, true), 2);
    CHECK(on.checker.minterm.debug_equality_switches(kEvent1).empty());
    check_all(on, events(kInts, {"a"}));
  }
}

TEST_CASE("Chains shorter than the minimum keep their tests",
          "[MintermTreeEvaluator][Optimizations][Switch]") {
  const std::string filter = "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer1 = 3]";
  CHECK(checker(filter, switches(true, true), 4)
          .checker.minterm.debug_equality_switches(kEvent1)
          .empty());
  CHECK(checker(filter, switches(true, true), 3)
          .checker.minterm.debug_equality_switches(kEvent1)
        == std::vector<size_t>{3});
}

TEST_CASE("Layouts other than the branch walk ignore the equality switch",
          "[MintermTreeEvaluator][Optimizations][Switch][Layout]") {
  const std::string filter = "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer1 = 3]";
  for (TLS layout :
       {TLS::Pointer, TLS::PointerDirectEval, TLS::ArrayCompact, TLS::ArrayImplicit}) {
    INFO("layout " << static_cast<int>(layout));
    CeqlParityChecker on = checker(filter, switches(true, true), 2, layout);
    CHECK(on.checker.minterm.debug_equality_switches(kEvent1).empty());
    CHECK(on.checker.minterm.describe().find("equality switches: not used by this tree "
                                             "layout")
          != std::string::npos);
    check_all(on, events(kInts, {"a"}));
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
