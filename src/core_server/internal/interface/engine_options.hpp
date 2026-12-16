#pragma once

#include <cstddef>
#include <memory>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"

namespace CORE::Internal::Interface {

// Engine-wide switches chosen when a server (Backend) is created. They are
// meant for experimenting: with the defaults the engine behaves exactly as it
// always has, and each field turns on one optional optimization so the same
// binary can be benchmarked with it on and off.
struct EngineOptions {
  // How each query computes its per-event predicate Bitset.
  Optimizations::PredicateEvaluationStrategy
    predicate_evaluation = Optimizations::PredicateEvaluationStrategy::Default;

  // How the minterm-tree optimization orders atoms before building a tree.
  // Only meaningful when predicate_evaluation == MintermTree; inert otherwise.
  Optimizations::AtomOrderingStrategy
    atom_ordering = Optimizations::AtomOrderingStrategy::AsDiscovered;

  // How the minterm-tree optimization treats string equality/inequality
  // against a literal. Only meaningful when predicate_evaluation ==
  // MintermTree; inert otherwise.
  Optimizations::StringEqualityStrategy
    string_equality = Optimizations::StringEqualityStrategy::Opaque;

  // How the minterm-tree optimization stores and walks a built tree (backlog
  // item 26's proof of concept). Only meaningful when predicate_evaluation ==
  // MintermTree; inert otherwise.
  Optimizations::TreeLayoutStrategy
    tree_layout = Optimizations::TreeLayoutStrategy::PointerBranch;

  // Whether the minterm-tree optimization gives structurally identical opaque
  // atoms one shared boolean (backlog item 33). Only meaningful when
  // predicate_evaluation == MintermTree; inert otherwise.
  Optimizations::OpaqueAtomMergingStrategy
    opaque_atom_merging = Optimizations::OpaqueAtomMergingStrategy::Off;

  // Whether the minterm-tree optimization removes tests that cannot change the
  // answer, like the baseline's AND stopping at its first false atom (backlog
  // items 36 and 38). Only meaningful when predicate_evaluation == MintermTree;
  // inert otherwise. Never changes a result.
  Optimizations::ShortCircuitStrategy
    short_circuit = Optimizations::ShortCircuitStrategy::Off;

  // Backlog item 37: with the minterm tree's branch walk (the default
  // layout), every chain of at least this many equality tests on one
  // attribute (`x == c1`, `x == c2`, ... on integers or strings) is walked as
  // one table lookup instead of one test per constant. 0 (the default) is
  // off; 1 counts as 2. Only meaningful when predicate_evaluation ==
  // MintermTree; inert otherwise. Never changes a result. Weakly typed
  // (alias) comparisons qualify only once they are CompareWithConstant, i.e.
  // with switches.specialize_weak_attributes and inline_literal_comparisons.
  size_t equality_switch_min_chain = 0;

  // Backlog item 37, follow-up: which chains get the switch above. All (the
  // default) switches integer and string chains, as first built; IntegersOnly
  // leaves string chains as tests, because their bisection mispredicts and
  // loses to the chain (S15, 2026-12-06). Inert while the switch is off.
  Optimizations::EqualitySwitchKeys
    equality_switch_keys = Optimizations::EqualitySwitchKeys::All;

  // Backlog items 20 and 57: an explicit order in which the minterm tree
  // refines its atoms, per event type, found from event data outside the
  // engine (core_bench --order-search). nullptr (the default) keeps
  // atom_ordering's order. See optimizations/atom_order.hpp for what the
  // order means; results are identical in any order.
  std::shared_ptr<const Optimizations::AtomOrder> atom_order = nullptr;

  // Backlog item 6: what one test of the minterm tree is, an atom (the
  // default) or a whole predicate combining several atoms, evaluated by its
  // own eval(). See optimizations/split_granularity_strategy.hpp. Only
  // meaningful when predicate_evaluation == MintermTree; inert otherwise.
  // Never changes a result. A given atom_order needs Atoms (its permutation is
  // over atoms).
  Optimizations::SplitGranularity split_granularity = Optimizations::SplitGranularity::Atoms;

  // Backlog item 65: what the minterm tree does with an event type whose tree
  // would exceed the leaf cap: evaluate it directly (the default, today's
  // behaviour), or first retry it with whole-predicate tests (item 6). See
  // optimizations/leaf_cap_fallback_strategy.hpp. Only meaningful when
  // predicate_evaluation == MintermTree; inert otherwise. Never changes a
  // result.
  Optimizations::LeafCapFallback leaf_cap_fallback = Optimizations::LeafCapFallback::Direct;

  // Backlog item 68: how far a built minterm tree is reduced: R2 at the
  // leaves only (the default, today's behaviour), at every level (equal
  // subtrees), or also R1 (equal subtrees stored once, a DAG). See
  // optimizations/tree_reduction_strategy.hpp. Only meaningful when
  // predicate_evaluation == MintermTree; inert otherwise. Never changes a
  // result.
  Optimizations::TreeReduction tree_reduction = Optimizations::TreeReduction::Leaves;

  // Engine-level fixes of per-event predicate-evaluation costs (backlog items
  // 18, 35, 8), each off by default. Unlike the fields above they apply to
  // BOTH the baseline and the minterm tree; see evaluation_context.hpp.
  Evaluation::EngineSwitches switches;
};

}  // namespace CORE::Internal::Interface
