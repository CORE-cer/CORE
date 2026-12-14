#pragma once

namespace CORE::Internal::Optimizations {

// What the minterm tree does when an event type's tree would have more than
// MintermTreeEvaluator::kMaxLeavesPerTree leaves (backlog item 65). Only
// meaningful when predicate_evaluation == MintermTree; inert otherwise. Every
// value gives the same bitset for every event; what changes is how the
// event type is evaluated.
//
//   Direct       today's behaviour: the type gets no tree, and its events are
//                evaluated predicate by predicate, as the baseline does.
//   Predicates   first rebuild the type's tree with whole-predicate tests
//                (SplitGranularity::Predicates, backlog item 6): a predicate
//                combining several atoms is one test, so the tree has at
//                most one leaf per combination of predicate values and is
//                usually far smaller. Such a tree never makes an event
//                evaluate more atoms than the baseline. Only if that tree is
//                too large as well (or cannot be built) is the type evaluated
//                directly. A type whose predicates are all single atoms is not
//                retried: its whole-predicate tree would be the same tree.
// Dependency-free (like the other *_strategy.hpp headers) so the rest of the
// engine can name the strategy without knowing how it is implemented.
enum class LeafCapFallback {
  Direct,
  Predicates,
};

}  // namespace CORE::Internal::Optimizations
