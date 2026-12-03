#pragma once

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"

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
    tree_layout = Optimizations::TreeLayoutStrategy::PointerDirectEval;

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

  // Engine-level fixes of per-event predicate-evaluation costs (backlog items
  // 18, 35, 8), each off by default. Unlike the fields above they apply to
  // BOTH the baseline and the minterm tree; see evaluation_context.hpp.
  Evaluation::EngineSwitches switches;
};

}  // namespace CORE::Internal::Interface
