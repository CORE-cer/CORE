#pragma once

#include <vector>

#include "shared/datatypes/aliases/event_type_id.hpp"

namespace CORE::Internal::Evaluation {

// Engine-level per-event optimizations of predicate evaluation, each off by
// default so the engine behaves exactly as it always has unless one is turned
// on. Unlike the minterm-tree strategies (optimizations/*_strategy.hpp), every
// switch here applies to BOTH ways of evaluating predicates, the baseline loop
// and the minterm tree, so a benchmark can compare the tree with today's
// baseline (every switch off) and with a baseline that has the same fixes
// (every switch on). None of them changes any result: the per-event bitsets
// are identical with a switch on or off.
struct EngineSwitches {
  // Backlog item 18. CheckStreamTypePredicate / CheckEventNamePredicate read
  // only the event's type, so their value is a constant per event type
  // (true or false). With this on, it is computed once per type when the query
  // is built instead of on every event: the minterm tree writes it into every
  // leaf of that type's tree, the baseline starts each event from a per-type
  // bitset that already holds it.
  bool fold_type_checks = false;

  // Backlog item 35. With this on, the predicate bitset reaches the automaton
  // by reference instead of being allocated anew for every event: the minterm
  // tree hands over the leaf's precomputed bitset itself when it is the
  // complete answer, and both strategies otherwise fill one buffer that is
  // reused from event to event.
  bool bitset_by_reference = false;

  // Backlog item 8. A weakly typed predicate (written on an alias such as
  // `X[...]`) looks its attributes up by name, through the query catalog, on
  // every read. With this on, each one gets a copy specialized per event type,
  // reading the attribute at its known position directly
  // (PhysicalPredicate::specialize_for).
  bool specialize_weak_attributes = false;

  // Backlog item 55, a refinement of specialize_weak_attributes (alone it
  // changes nothing: it acts on the per-type copies that switch makes). In
  // those copies, a comparison between an attribute read by position and a
  // literal (`X[value = 5]`, `X[5 < value]`) becomes the class the strongly
  // typed path already uses for that shape, CompareWithConstant: one virtual
  // call per test and the literal stored inline, instead of CompareMathExprs'
  // three virtual calls (comparison, attribute, literal). See
  // CEA::SpecializeOptions::literal_comparisons.
  bool inline_literal_comparisons = false;

  bool any() const {
    return fold_type_checks || bitset_by_reference || specialize_weak_attributes
           || inline_literal_comparisons;
  }
};

// What a predicate evaluator needs to know about the query besides its
// predicates, for the switches above: the switches themselves, and the event
// types this query can receive (the query catalog's relevant types; the
// per-type precomputations are built for exactly these). Both default to
// empty, which means "no switch, today's behaviour", so every existing caller
// keeps working without passing anything.
struct EvaluationContext {
  EngineSwitches switches;
  std::vector<Types::UniqueEventTypeId> event_types;
};

}  // namespace CORE::Internal::Evaluation
