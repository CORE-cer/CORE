#pragma once

namespace CORE::Internal::Optimizations {

// Whether the minterm-tree optimization removes tests that cannot change the
// answer, the way the baseline's AND stops at its first false atom (backlog
// items 36 and 38). Only meaningful when predicate_evaluation == MintermTree;
// inert otherwise. Every value gives the same bitset for every event; only the
// number of atoms an event tests changes.
//
// The case both address (taxis): predicates `pickup = A AND dropoff = B`. The
// baseline tests one pickup per predicate for a typical trip and stops; the
// tree also tests dropoffs whose predicate is already false (its pickup did
// not match), because they can still go either way.
//   Off                today's tree.
//   SkipDecidedAtoms   item 36, while the tree is built: a region is not split
//                      on an atom once every predicate containing that atom is
//                      already decided there (true or false whatever the atom
//                      says). With the atoms in the order they were discovered
//                      (the default) and each predicate owning its atoms (as
//                      compiled queries do), the tree then never tests an atom
//                      the short-circuiting baseline would skip.
//   DontCareReduction  item 38, after the tree is built (OBDD-style reduction
//                      with don't-cares): a test is removed when one of its two
//                      children already gives the right answer for every event
//                      that reaches the test. The events that used to go to the
//                      other child now walk the kept one, so their path can get
//                      longer; the typical path gets shorter.
//   Both               36 while building, then 38.
// Dependency-free (like the other *_strategy.hpp headers) so the rest of the
// engine can name the strategy without knowing how it is implemented.
enum class ShortCircuitStrategy {
  Off,
  SkipDecidedAtoms,
  DontCareReduction,
  Both,
};

inline bool skips_decided_atoms(ShortCircuitStrategy strategy) {
  return strategy == ShortCircuitStrategy::SkipDecidedAtoms
         || strategy == ShortCircuitStrategy::Both;
}

inline bool reduces_dont_cares(ShortCircuitStrategy strategy) {
  return strategy == ShortCircuitStrategy::DontCareReduction
         || strategy == ShortCircuitStrategy::Both;
}

}  // namespace CORE::Internal::Optimizations
