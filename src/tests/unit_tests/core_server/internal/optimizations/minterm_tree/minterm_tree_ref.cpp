// Backlog item 35 (EngineSwitches::bitset_by_reference) on the minterm tree:
// with the type checks folded (item 18) and nothing else evaluated per event,
// the leaf reached is the complete answer and is handed over as it is; in
// every other case the answer is assembled in the caller's reused buffer. The
// original baseline (no switch) is the ground truth: CeqlParityChecker checks
// both evaluate() paths against it on every event.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/bitset.hpp"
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

Evaluation::EngineSwitches switches_with(bool fold, bool by_reference) {
  Evaluation::EngineSwitches switches;
  switches.fold_type_checks = fold;
  switches.bitset_by_reference = by_reference;
  return switches;
}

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

CeqlParityChecker checker(const std::string& filter, TLS layout, bool fold) {
  return CeqlParityChecker(filter,
                           process_catalog,
                           StringEqualityStrategy::Opaque,
                           OpaqueAtomMergingStrategy::Off,
                           layout,
                           switches_with(fold, /*by_reference=*/true));
}

}  // namespace

TEST_CASE(
  "The tree's bitset by reference gives the original bitsets through every layout",
  "[MintermTreeEvaluator][Optimizations][Ref]") {
  const std::vector<std::string> filters = {
    "X[Integer1 > 5] AND Y[Integer2 < 3]",           // a tree for each type
    "X[Double1 > 2.5]",                              // event2 has no tree
    "X[Integer1 > 5 OR Integer2 = 1]",               // a weak OR (admits any type)
    "X[Integer2 != 0 AND Integer1 / Integer2 > 1]",  // evaluated per event
    "X[Integer1 > 5] AND X[Integer1 > 7]",           // related atoms
  };
  for (const std::string& filter : filters) {
    for (TLS layout : kAllLayouts) {
      for (bool fold : {false, true}) {
        INFO("filter: " << filter << ", layout " << static_cast<int>(layout)
                        << ", fold: " << fold);
        CeqlParityChecker parity = checker(filter, layout, fold);
        for (Types::EventWrapper& event : sample_events()) {
          parity.check(event);  // operator() and evaluate(), both strategies
        }
      }
    }
  }
}

TEST_CASE("With the type checks folded, the leaf itself is the answer",
          "[MintermTreeEvaluator][Optimizations][Ref]") {
  for (TLS layout : kAllLayouts) {
    INFO("layout " << static_cast<int>(layout));
    CeqlParityChecker parity = checker("X[Double1 > 2.5]", layout, /*fold=*/true);
    MintermTreeEvaluator& minterm = parity.checker.minterm;
    Bitset scratch;

    // Two event1 events on the same side of the threshold reach the same leaf:
    // the same bitset object is handed out, not a copy, and scratch is unused.
    Types::EventWrapper low_a = make_event_type_1("a", 0, 0, 1.0, 0.0);
    Types::EventWrapper low_b = make_event_type_1("b", 9, 9, 2.0, 0.0);
    Types::EventWrapper high = make_event_type_1("a", 0, 0, 3.0, 0.0);
    const Bitset* leaf_low = &minterm.evaluate(low_a, scratch);
    REQUIRE(&minterm.evaluate(low_b, scratch) == leaf_low);
    REQUIRE(leaf_low != &scratch);
    const Bitset* leaf_high = &minterm.evaluate(high, scratch);
    REQUIRE(leaf_high != leaf_low);
    REQUIRE(leaf_high != &scratch);
    REQUIRE(*leaf_high != *leaf_low);

    // event2 has no tree: its answer is the per-type base, also handed out as
    // it is (the same object for every event2).
    Types::EventWrapper other_a = make_event_type_2(1, 2);
    Types::EventWrapper other_b = make_event_type_2(5, 6);
    const Bitset* base = &minterm.evaluate(other_a, scratch);
    REQUIRE(&minterm.evaluate(other_b, scratch) == base);
    REQUIRE(base != &scratch);
  }
}

TEST_CASE("A predicate still evaluated per event makes the tree fill the buffer",
          "[MintermTreeEvaluator][Optimizations][Ref]") {
  // A guarded integer division could trap if the tree evaluated it early (see
  // speculation_safety.hpp), so its predicate stays out of the trees and is
  // evaluated on every event, short-circuit included: the leaf alone is not the
  // answer. (A weakly typed top-level OR, which admits any event type, is NOT
  // such a case: the tree handles ORs.)
  CeqlParityChecker
    parity = checker("X[Integer2 != 0 AND Integer1 / Integer2 > 1] AND X[Double1 > 2.5]",
                     TLS::PointerDirectEval,
                     /*fold=*/true);
  Bitset scratch;
  for (Types::EventWrapper& event : sample_events()) {
    REQUIRE(&parity.checker.minterm.evaluate(event, scratch) == &scratch);
    parity.check(event);
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
