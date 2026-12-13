#pragma once

namespace CORE::Internal::Optimizations {

// What one test of the minterm tree is (backlog item 6). Only meaningful when
// predicate_evaluation == MintermTree; inert otherwise. Every value gives the
// same bitset for every event; what changes is what one decision node calls,
// how many leaves the tree has, and how many atoms an event tests.
//
//   Atoms        today's tree: every node tests one atom (`pickup = A`), and
//                the predicates only fill the leaves' bitsets. An atom shared
//                by several predicates is tested once per event; a predicate
//                `a AND b` can be split on `b` even where `a` already failed
//                (items 36/38 remove most of those tests).
//   Predicates   a predicate combining several atoms (And/Or/Not) is ONE test:
//                the node calls the predicate's own eval(), so the
//                baseline's short-circuit runs inside it. A one-atom
//                predicate is still its atom. Since every node evaluates one
//                predicate exactly like the baseline does, and an event only
//                meets some of the predicates, an event never tests more atoms
//                than the baseline (whatever the order or the reductions).
//                What it loses: a false AND does not say which conjunct
//                failed, and an atom shared by two predicates is evaluated
//                inside each.
//   Hybrid       Predicates for the compound predicates that share no atom
//                with another predicate of the same event type, Atoms for the
//                others, so shared atoms keep being tested once.
// Dependency-free (like the other *_strategy.hpp headers) so the rest of the
// engine can name the strategy without knowing how it is implemented.
enum class SplitGranularity {
  Atoms,
  Predicates,
  Hybrid,
};

}  // namespace CORE::Internal::Optimizations
