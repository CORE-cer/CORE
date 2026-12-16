#pragma once

namespace CORE::Internal::Optimizations {

// How far a built minterm tree is reduced, as a decision diagram (backlog
// item 68). Only meaningful when predicate_evaluation == MintermTree; inert
// otherwise. Every value gives the same bitset for every event.
//
//   Leaves         today's behaviour: reduce() removes a test only when its
//                  two children are LEAVES with the same bitset (OBDD rule R2
//                  at the leaves).
//   EqualSubtrees  R2 at every level: a test whose two children are equal
//                  SUBTREES (same tests in the same shape, same leaves) is
//                  removed too, since whichever way it sends an event, the
//                  event meets the same tests and lands on the same answer.
//                  Exact and solver-free (equal subtrees are found with a
//                  unique table, as a BDD package does), and it never makes a
//                  path longer. Item 38's don't-care reduction (`_obdd`) also
//                  removes such tests, through Z3, within its check budget;
//                  this catches them without it.
//   Shared         EqualSubtrees, and then the walk runs on a DAG: equal
//                  subtrees are stored once (OBDD rule R1), so with both
//                  rules the diagram is the reduced OBDD of the tree's
//                  function for its atom order (Bryant), the smallest one.
//                  Saves memory only: every event meets exactly the tests it
//                  meets with EqualSubtrees. Walked like the branch walk;
//                  other layouts keep the tree.
// Dependency-free (like the other *_strategy.hpp headers) so the rest of the
// engine can name the strategy without knowing how it is implemented.
enum class TreeReduction {
  Leaves,
  EqualSubtrees,
  Shared,
};

inline bool reduces_equal_subtrees(TreeReduction reduction) {
  return reduction != TreeReduction::Leaves;
}

}  // namespace CORE::Internal::Optimizations
