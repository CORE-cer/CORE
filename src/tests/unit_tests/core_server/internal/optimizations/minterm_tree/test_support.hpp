#pragma once

// Shared helpers for the minterm-tree unit tests.
//
// The core idea of every test here is *parity*: build the baseline
// Evaluation::PredicateEvaluator and the MintermTreeEvaluator from the very
// same predicates, feed both the same events, and require identical Bitsets.
// The minterm tree is only an optimization, so any difference is a bug.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/predicate_evaluator.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/minterm_tree/minterm_tree_evaluator.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree_printing.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

// ---------------------------------------------------------------------------
// Events for hand-built predicates (no catalog involved).
// All of them are unique event type 0.
// ---------------------------------------------------------------------------

// One int64_t attribute at position 0.
inline Types::EventWrapper make_int_event(int64_t integer_val) {
  auto event = std::make_shared<Types::Event>(0,
                                              std::vector<std::shared_ptr<Types::Value>>{
                                                std::make_unique<Types::IntValue>(
                                                  integer_val)});
  return Types::EventWrapper(std::move(event));
}

// One double attribute at position 0.
inline Types::EventWrapper make_double_event(double double_val) {
  auto event = std::make_shared<Types::Event>(0,
                                              std::vector<std::shared_ptr<Types::Value>>{
                                                std::make_unique<Types::DoubleValue>(
                                                  double_val)});
  return Types::EventWrapper(std::move(event));
}

// An int64_t at position 0 and a string at position 1.
inline Types::EventWrapper
make_int_and_string_event(int64_t integer_val, std::string str_val) {
  auto event = std::make_shared<Types::Event>(
    0,
    std::vector<std::shared_ptr<Types::Value>>{std::make_unique<Types::IntValue>(
                                                 integer_val),
                                               std::make_unique<Types::StringValue>(
                                                 str_val)});
  return Types::EventWrapper(std::move(event));
}

// Hand-built atom on attribute 0 of event type 0: `attribute <Comp> threshold`.
template <CEA::ComparisonType Comp>
std::unique_ptr<CEA::PhysicalPredicate> compare_int(int64_t threshold) {
  return std::make_unique<CEA::CompareWithConstant<Comp, int64_t>>(0, 0, threshold);
}

template <CEA::ComparisonType Comp>
std::unique_ptr<CEA::PhysicalPredicate> compare_double(double threshold) {
  return std::make_unique<CEA::CompareWithConstant<Comp, double>>(0, 0, threshold);
}

inline std::unique_ptr<CEA::PhysicalPredicate> greater_than(int64_t threshold) {
  return compare_int<CEA::ComparisonType::GREATER>(threshold);
}

inline std::unique_ptr<CEA::PhysicalPredicate> less_than(int64_t threshold) {
  return compare_int<CEA::ComparisonType::LESS>(threshold);
}

// ---------------------------------------------------------------------------
// Parity checkers
// ---------------------------------------------------------------------------

// Holds a baseline PredicateEvaluator and a MintermTreeEvaluator built from
// the same predicate objects. `baseline` is always the ORIGINAL evaluation
// (no engine switch): it is the ground truth. With a non-default `context`
// (engine switches, the query's event types), `improved` is the baseline built
// with that context and `minterm` gets it too, and check() requires both to
// agree with the original.
class ParityChecker {
 public:
  Evaluation::PredicateEvaluator baseline;
  Evaluation::PredicateEvaluator improved;
  MintermTreeEvaluator minterm;

  explicit ParityChecker(
    std::vector<std::unique_ptr<CEA::PhysicalPredicate>>&& predicates,
    size_t max_leaves_per_tree = MintermTreeEvaluator::kMaxLeavesPerTree,
    AtomOrderingStrategy atom_ordering = AtomOrderingStrategy::AsDiscovered,
    StringEqualityStrategy string_equality = StringEqualityStrategy::Opaque,
    TreeLayoutStrategy tree_layout = TreeLayoutStrategy::PointerBranch,
    OpaqueAtomMergingStrategy opaque_atom_merging = OpaqueAtomMergingStrategy::Off,
    const Evaluation::EvaluationContext& context = {},
    ShortCircuitStrategy short_circuit = ShortCircuitStrategy::Off,
    size_t equality_switch_min_chain = 0,
    EqualitySwitchKeys equality_switch_keys = EqualitySwitchKeys::All,
    std::shared_ptr<const AtomOrder> atom_order = nullptr,
    SplitGranularity split_granularity = SplitGranularity::Atoms,
    LeafCapFallback leaf_cap_fallback = LeafCapFallback::Direct,
    TreeReduction tree_reduction = TreeReduction::Leaves)
      : baseline(std::move(predicates)),
        improved(baseline.predicates,
                 PredicateEvaluationStrategy::Default,
                 AtomOrderingStrategy::AsDiscovered,
                 StringEqualityStrategy::Opaque,
                 TreeLayoutStrategy::PointerBranch,
                 OpaqueAtomMergingStrategy::Off,
                 context),
        minterm(baseline.predicates,
                max_leaves_per_tree,
                atom_ordering,
                string_equality,
                tree_layout,
                opaque_atom_merging,
                context,
                short_circuit,
                equality_switch_min_chain,
                equality_switch_keys,
                std::move(atom_order),
                split_granularity,
                leaf_cap_fallback,
                tree_reduction) {
    // Debugging aid: CORE_PRINT_MINTERM_TREES=1 shows the trees every test builds.
    if (print_trees_requested()) {
      std::cout << "\n" << minterm.trees_to_string() << std::endl;
    }
  }

  // Requires both evaluators to produce the same Bitset for `event`.
  void check(Types::EventWrapper& event, const std::string& label = "") {
    Bitset expected = baseline(event);
    Bitset actual = minterm(event);
    Bitset improved_actual = improved(event);
    INFO("event: " << label);
    INFO("baseline bitset:          " << expected.to_string());
    INFO("minterm tree bitset:      " << actual.to_string());
    INFO("improved baseline bitset: " << improved_actual.to_string());
    REQUIRE(actual == expected);
    REQUIRE(improved_actual == expected);
    // With the bitset by reference (item 35), also the path the engine takes,
    // with one scratch buffer reused across every event this checker sees.
    if (improved.switches.bitset_by_reference) {
      REQUIRE(improved.evaluate(event) == expected);
      REQUIRE(minterm.evaluate(event, minterm_scratch_) == expected);
    }
  }

 private:
  Bitset minterm_scratch_;
};

// Same as ParityChecker but for a query written in CEQL. The CompiledFilter it
// owns keeps the catalog, the parsed query and the QueryCatalog alive (the
// predicates hold references into them), so the real compiled predicates stay
// valid for the checker's life.
class CeqlParityChecker {
  CompiledFilter compiled_;

 public:
  ParityChecker checker;

  explicit CeqlParityChecker(
    const std::string& filter_clause,
    const CompiledFilter::CatalogSetup& setup = process_catalog,
    StringEqualityStrategy string_equality = StringEqualityStrategy::Opaque,
    OpaqueAtomMergingStrategy opaque_atom_merging = OpaqueAtomMergingStrategy::Off,
    TreeLayoutStrategy tree_layout = TreeLayoutStrategy::Pointer,
    Evaluation::EngineSwitches switches = {},
    ShortCircuitStrategy short_circuit = ShortCircuitStrategy::Off,
    size_t equality_switch_min_chain = 0,
    EqualitySwitchKeys equality_switch_keys = EqualitySwitchKeys::All,
    std::shared_ptr<const AtomOrder> atom_order = nullptr,
    SplitGranularity split_granularity = SplitGranularity::Atoms,
    LeafCapFallback leaf_cap_fallback = LeafCapFallback::Direct,
    TreeReduction tree_reduction = TreeReduction::Leaves)
      : compiled_(filter_clause, setup),
        checker(std::move(compiled_.predicates),
                MintermTreeEvaluator::kMaxLeavesPerTree,
                AtomOrderingStrategy::AsDiscovered,
                string_equality,
                tree_layout,
                opaque_atom_merging,
                Evaluation::EvaluationContext{switches,
                                              compiled_.query_catalog()
                                                .relevant_event_types()},
                short_circuit,
                equality_switch_min_chain,
                equality_switch_keys,
                std::move(atom_order),
                split_granularity,
                leaf_cap_fallback,
                tree_reduction) {}

  CeqlParityChecker(const CeqlParityChecker&) = delete;
  CeqlParityChecker& operator=(const CeqlParityChecker&) = delete;

  void check(Types::EventWrapper& event, const std::string& label = "") {
    checker.check(event, label);
  }
};

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
