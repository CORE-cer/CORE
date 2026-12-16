#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"

namespace CORE::Internal::Optimizations {

// Whether this build of the engine contains the minterm-tree optimization
// (CMake option CORE_ENABLE_MINTERM_OPTIMIZATION).
bool is_minterm_tree_available();

// Builds the evaluator for `strategy` from a query's predicates, or returns
// nullptr for PredicateEvaluationStrategy::Default (meaning "use the baseline
// loop"). Throws std::runtime_error if the strategy is not compiled in.
// Building can be expensive (it runs the SMT solver), so call it once per query.
// `atom_ordering`/`string_equality`/`tree_layout`/`opaque_atom_merging` are
// only meaningful for
// MintermTree; ignored otherwise. `context` carries the engine switches and the
// query's event types (see evaluation/evaluation_context.hpp). `short_circuit`
// (backlog items 36, 38), `equality_switch_min_chain` (backlog item 37, 0 =
// off) and `equality_switch_keys` (which chains it covers) are only meaningful
// for MintermTree, too, as is `atom_order` (backlog items 20/57, nullptr =
// none): an explicit refine order per event type, see atom_order.hpp, and
// `split_granularity` (backlog item 6): atoms or whole predicates as the
// tree's tests, see split_granularity_strategy.hpp, and `leaf_cap_fallback`
// (backlog item 65): what a type whose tree is too large falls back to, see
// leaf_cap_fallback_strategy.hpp, and `tree_reduction` (backlog item 68): how
// far a built tree is reduced, see tree_reduction_strategy.hpp.
//
// Lives in a .cpp so that only that one translation unit ever includes the
// optimization's heavy dependencies.
std::shared_ptr<OptimizedPredicateEvaluator> make_optimized_predicate_evaluator(
  PredicateEvaluationStrategy strategy,
  const std::vector<std::shared_ptr<CEA::PhysicalPredicate>>& predicates,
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
  TreeReduction tree_reduction = TreeReduction::Leaves);

}  // namespace CORE::Internal::Optimizations
