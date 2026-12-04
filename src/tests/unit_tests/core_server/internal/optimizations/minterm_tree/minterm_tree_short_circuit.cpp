// ShortCircuitStrategy (backlog items 36 and 38) on real CEQL, through Z3: the
// taxis shape (predicates `pickup = A AND dropoff = B`), here with the fixture's
// Integer1 as the pickup zone and Integer2 as the dropoff zone, written on an
// alias (weakly typed, like every benchmarked query). Without the options a
// typical event tests 5 atoms; with either option, the 3 pickups the
// short-circuiting baseline tests. Every option and layout must keep the
// baseline's bitsets, queries with one atom per predicate must keep exactly
// today's tree, and an atom that could fail stays out of the trees. The
// generic rules themselves are brute-forced in tree_core/short_circuit.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using SCS = ShortCircuitStrategy;
using TLS = TreeLayoutStrategy;

constexpr SCS kOptions[] = {SCS::SkipDecidedAtoms, SCS::DontCareReduction, SCS::Both};
constexpr TLS kAllLayouts[] = {TLS::Pointer,
                               TLS::PointerDirectEval,
                               TLS::ArrayCompact,
                               TLS::ArrayImplicit,
                               TLS::PointerBranch};

// taxis q1, with zones as integers: pickups 1, 2, 3 and dropoffs 11, 12, 13.
const std::string kTaxisShaped =
  "X[Integer1 = 1 AND Integer2 = 11] AND "
  "X[Integer1 = 2 AND Integer2 = 12] AND "
  "X[Integer1 = 3 AND Integer2 = 13]";

CeqlParityChecker checker(const std::string& filter,
                          SCS option,
                          TLS layout = TLS::PointerDirectEval,
                          StringEqualityStrategy strings = StringEqualityStrategy::Opaque,
                          Evaluation::EngineSwitches switches = {}) {
  return CeqlParityChecker(filter,
                           process_catalog,
                           strings,
                           OpaqueAtomMergingStrategy::Off,
                           layout,
                           switches,
                           option);
}

// Every combination of pickup and dropoff around the zones, on both event types.
std::vector<Types::EventWrapper> zone_grid() {
  std::vector<Types::EventWrapper> events;
  for (int64_t pickup = 0; pickup <= 4; pickup++) {
    for (int64_t dropoff = 10; dropoff <= 14; dropoff++) {
      events.push_back(make_event_type_1("s", pickup, dropoff, 0.0, 0.0));
      events.push_back(make_event_type_2(pickup, dropoff));
    }
  }
  return events;
}

// The printed trees without describe()'s first line (which names the option).
std::string trees_without_summary(const MintermTreeEvaluator& evaluator) {
  const std::string text = evaluator.trees_to_string();
  return text.substr(text.find('\n'));
}

}  // namespace

TEST_CASE("Taxis shape: a typical event tests the baseline's 3 atoms instead of 5",
          "[MintermTreeEvaluator][Optimizations][ShortCircuit]") {
  auto typical = make_event_type_1("s", 0, 0, 0.0, 0.0);  // no zone matches
  CeqlParityChecker off = checker(kTaxisShaped, SCS::Off);
  REQUIRE(off.checker.minterm.debug_path_length(typical) == 5);

  for (SCS option : kOptions) {
    INFO("option " << static_cast<int>(option));
    CeqlParityChecker parity = checker(kTaxisShaped, option);
    INFO(parity.checker.minterm.trees_to_string());
    REQUIRE(parity.checker.minterm.debug_path_length(typical) == 3);
    // The leaves' regions are exact again after the reduction (printing).
    REQUIRE(parity.checker.minterm.debug_leaves_partition(0));
    for (auto& event : zone_grid()) parity.check(event);
  }

  // The removals are reported (two dropoff tests per event type's tree).
  CeqlParityChecker reduced = checker(kTaxisShaped, SCS::DontCareReduction);
  REQUIRE(reduced.checker.minterm.debug_dont_care_removed_count(0) == 2);
  REQUIRE(reduced.checker.minterm.describe().find("don't-care reduction (4 tests "
                                                  "removed)")
          != std::string::npos);
}

TEST_CASE("Taxis shape: the trip with a matching dropoff walks one test more",
          "[MintermTreeEvaluator][Optimizations][ShortCircuit]") {
  // Pickup matches nothing, dropoff is the first predicate's: today it stops at
  // "dropoff = 11?" (2 tests), which also tells Z3 that the other dropoffs
  // cannot match. Both options remove that test (its predicate is already
  // false), so this event walks the three pickup tests instead: one more than
  // today, and exactly what the short-circuiting baseline evaluates.
  auto event = make_event_type_1("s", 0, 11, 0.0, 0.0);
  REQUIRE(checker(kTaxisShaped, SCS::Off).checker.minterm.debug_path_length(event) == 2);
  for (SCS option : kOptions) {
    INFO("option " << static_cast<int>(option));
    REQUIRE(checker(kTaxisShaped, option).checker.minterm.debug_path_length(event) == 3);
  }
}

TEST_CASE("Taxis shape with interned strings, every layout and every engine switch",
          "[MintermTreeEvaluator][Optimizations][ShortCircuit][Layout]") {
  // The real taxis queries compare strings; interned, they are modeled like
  // the integers above. String holds the pickup here, Integer2 the dropoff.
  const std::string filter =
    "X[String = 'a' AND Integer2 = 11] AND "
    "X[String = 'b' AND Integer2 = 12] AND "
    "X[String = 'c' AND Integer2 = 13]";
  Evaluation::EngineSwitches all;
  all.fold_type_checks = true;
  all.bitset_by_reference = true;
  all.specialize_weak_attributes = true;
  auto typical = make_event_type_1("z", 0, 0, 0.0, 0.0);
  for (SCS option : kOptions) {
    for (TLS layout : kAllLayouts) {
      for (bool switches : {false, true}) {
        INFO("option " << static_cast<int>(option) << ", layout "
                       << static_cast<int>(layout) << ", switches " << switches);
        CeqlParityChecker parity = checker(filter,
                                           option,
                                           layout,
                                           StringEqualityStrategy::InternedEquality,
                                           switches ? all : Evaluation::EngineSwitches{});
        REQUIRE(parity.checker.minterm.debug_path_length(typical) == 3);
        for (const char* pickup : {"a", "b", "c", "z"}) {
          for (int64_t dropoff = 10; dropoff <= 14; dropoff++) {
            auto event = make_event_type_1(pickup, 0, dropoff, 0.0, 0.0);
            parity.check(event, std::string(pickup) + "/" + std::to_string(dropoff));
          }
        }
      }
    }
  }
}

TEST_CASE("One atom per predicate: the options leave the tree exactly as it was",
          "[MintermTreeEvaluator][Optimizations][ShortCircuit]") {
  // Every benchmarked query but taxis looks like this: no predicate combines
  // atoms, so there is nothing to short-circuit, and the trees must not change.
  const std::vector<std::string> filters = {
    "X[Integer1 > 5] AND X[Integer1 > 10] AND X[Integer2 = 3]",
    "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer1 = 3] AND X[Integer1 = 4]",
    "X[Integer1 > 5] AND Y[Integer2 < 3]",
  };
  for (const std::string& filter : filters) {
    INFO("filter " << filter);
    const std::string off = trees_without_summary(
      checker(filter, SCS::Off).checker.minterm);
    for (SCS option : kOptions) {
      INFO("option " << static_cast<int>(option));
      REQUIRE(trees_without_summary(checker(filter, option).checker.minterm) == off);
    }
  }
}

TEST_CASE("A guarded division stays out of the trees with the options on",
          "[MintermTreeEvaluator][Optimizations][ShortCircuit]") {
  // Removing tests widens which events reach the remaining ones. That is safe
  // only because an atom that can fail (an integer division by an attribute)
  // is never in a tree: its predicate is evaluated directly, short-circuit
  // included, so a zero divisor is still never divided by.
  const std::string filter =
    "X[Integer2 != 0 AND Integer1 / Integer2 > 1] AND "
    "X[Integer1 = 1 AND Integer2 = 11] AND "
    "X[Integer1 = 2 AND Integer2 = 12]";
  for (SCS option : kOptions) {
    INFO("option " << static_cast<int>(option));
    CeqlParityChecker parity = checker(filter, option);
    REQUIRE(parity.checker.minterm.trees_to_string().find("(direct: ")
            != std::string::npos);
    for (int64_t integer1 = -2; integer1 <= 3; integer1++) {
      for (int64_t integer2 : {0, 1, 11, 12, -1}) {
        auto event = make_event_type_1("s", integer1, integer2, 0.0, 0.0);
        parity.check(event);
      }
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
