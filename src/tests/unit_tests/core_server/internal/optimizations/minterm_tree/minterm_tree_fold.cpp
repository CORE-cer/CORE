// Backlog item 18 (EngineSwitches::fold_type_checks) on the minterm tree: the
// type checks (CheckStreamTypePredicate, CheckEventNamePredicate) are not
// evaluated per event any more; each type's values are folded into every leaf
// of that type's tree, and into a per-type base for types without a tree. The
// original baseline (no switch) is the ground truth throughout: the checker
// also compares the baseline built with the switch (its per-type plans).
// The Z3-free parts (value_for_event_type, the baseline plans) are in
// tree_core/type_only_predicates.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using TLS = TreeLayoutStrategy;

constexpr TLS kAllLayouts[] = {TLS::Pointer,
                               TLS::PointerDirectEval,
                               TLS::ArrayCompact,
                               TLS::ArrayImplicit,
                               TLS::PointerBranch};

Evaluation::EngineSwitches fold_switches(bool fold) {
  Evaluation::EngineSwitches switches;
  switches.fold_type_checks = fold;
  return switches;
}

// Events of both fixture types over a small grid of values.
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

const std::vector<std::string> kFilters = {
  "X[Integer1 > 5] AND Y[Integer2 < 3]",  // a tree for each type
  "X[Integer1 > 5 AND Double1 < 2.5]",    // event1 only: event2 has no tree
  "X[Integer1 > 5 OR Integer2 = 1]",      // weak OR: admits any type, stays per event
  "X[Integer1 > 5] AND X[Integer1 > 7]",  // related atoms on one attribute
};

}  // namespace

TEST_CASE("Folded type checks give the original bitsets through every layout",
          "[MintermTreeEvaluator][Optimizations][Fold]") {
  for (const std::string& filter : kFilters) {
    for (TLS layout : kAllLayouts) {
      for (bool fold : {false, true}) {
        INFO("filter: " << filter << ", layout " << static_cast<int>(layout)
                        << ", fold: " << fold);
        CeqlParityChecker parity(filter,
                                 process_catalog,
                                 StringEqualityStrategy::Opaque,
                                 OpaqueAtomMergingStrategy::Off,
                                 layout,
                                 fold_switches(fold));
        for (Types::EventWrapper& event : sample_events()) {
          parity.check(event);
        }
      }
    }
  }
}

TEST_CASE("Folding the type checks changes no tree: same leaves, same counts",
          "[MintermTreeEvaluator][Optimizations][Fold]") {
  for (const std::string& filter : kFilters) {
    INFO("filter: " << filter);
    CeqlParityChecker off(filter,
                          process_catalog,
                          StringEqualityStrategy::Opaque,
                          OpaqueAtomMergingStrategy::Off,
                          TLS::PointerDirectEval,
                          fold_switches(false));
    CeqlParityChecker on(filter,
                         process_catalog,
                         StringEqualityStrategy::Opaque,
                         OpaqueAtomMergingStrategy::Off,
                         TLS::PointerDirectEval,
                         fold_switches(true));
    for (Types::UniqueEventTypeId type :
         {Types::UniqueEventTypeId{0}, Types::UniqueEventTypeId{1}}) {
      REQUIRE(on.checker.minterm.debug_leaf_count(type)
              == off.checker.minterm.debug_leaf_count(type));
      REQUIRE(on.checker.minterm.debug_reduced_node_count(type)
              == off.checker.minterm.debug_reduced_node_count(type));
    }
    // The three type checks (stream S, names event1 and event2) are folded;
    // describe() says so only when the switch is on.
    REQUIRE(on.checker.minterm.describe().find("type checks folded: 3")
            != std::string::npos);
    REQUIRE(off.checker.minterm.describe().find("type checks folded")
            == std::string::npos);
  }
}

TEST_CASE("An event type without a tree gets its type checks from the per-type base",
          "[MintermTreeEvaluator][Optimizations][Fold]") {
  // Only event1 has Double1, so the weakly typed X[Double1 > 2.5] admits only
  // event1 and event2 has neither a tree nor direct evaluation: with folding
  // its whole answer is the base (its type checks).
  CeqlParityChecker parity("X[Double1 > 2.5]",
                           process_catalog,
                           StringEqualityStrategy::Opaque,
                           OpaqueAtomMergingStrategy::Off,
                           TLS::PointerDirectEval,
                           fold_switches(true));
  REQUIRE(parity.checker.minterm.debug_leaf_count(1) == 0);
  REQUIRE(!parity.checker.minterm.uses_direct_evaluation(1));
  for (int64_t i : {0, 4, 8}) {
    Types::EventWrapper event = make_event_type_2(i, i);
    parity.check(event);
    // The stream check and event2's name check hold, nothing else.
    Bitset bits = parity.checker.minterm(event);
    size_t set_bits = 0;
    for (size_t i = 0; i < bits.size(); i++) set_bits += bits.test(i) ? 1 : 0;
    REQUIRE(set_bits == 2);
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
