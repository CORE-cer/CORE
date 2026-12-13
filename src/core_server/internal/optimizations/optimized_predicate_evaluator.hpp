#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::Optimizations {

// The contract every alternative predicate-evaluation strategy fulfils: given an
// event, return the same Bitset the baseline PredicateEvaluator would (bit i set
// iff predicate i is satisfied). Kept separate from any implementation so the
// engine only depends on this small interface, never on Z3 or other heavy
// libraries an optimization may use.
//
// An instance is created once per query and then shared by every copy of that
// query's PredicateEvaluator (e.g. one per PARTITION BY partition), so
// implementations must not keep per-event mutable state.
class OptimizedPredicateEvaluator {
 public:
  virtual ~OptimizedPredicateEvaluator() = default;

  virtual Bitset operator()(Types::EventWrapper& event) = 0;

  // The same answer, by reference (EngineSwitches::bitset_by_reference,
  // backlog item 35): either a bitset this evaluator owns and never changes
  // (e.g. a minterm-tree leaf that is the complete answer), or `scratch` after
  // filling it. `scratch` belongs to the caller (one per PredicateEvaluator
  // copy, so this instance keeps no per-event state) and is reused from event
  // to event. The reference is valid until the next call with the same
  // scratch. The default fills scratch from operator().
  virtual const Bitset& evaluate(Types::EventWrapper& event, Bitset& scratch) {
    scratch = (*this)(event);
    return scratch;
  }

  // ---- Benchmark/debug hooks, never used by the engine --------------------
  // An evaluator that walks a tree may implement them so core_bench can time
  // the walk on its own (--method walk / walk_eval); see
  // MintermTreeEvaluator. The defaults say "not supported".

  // How many tree decisions `event` takes (0 if not applicable).
  virtual size_t debug_path_length(Types::EventWrapper& /*event*/) { return 0; }

  // What debug_path_tests() reports for one event.
  struct PathTests {
    size_t decisions = 0;  // nodes passed on the walk (= debug_path_length)
    size_t tests = 0;      // atoms evaluated, everything included (see below)
    size_t repeats = 0;    // of those, atoms already evaluated on this event
  };

  // Every atom this evaluator evaluates for `event` (backlog item 6), counted
  // like the baseline's PredicateEvaluator::debug_tests counts its own: a node
  // testing a whole predicate costs the atoms its And/Or reach before
  // stopping, an equality switch (item 37) costs one, and predicates
  // evaluated outside the tree (catch-all, or a type without a tree) count
  // too. `counter` keeps the repeats (CEA::TestCounter). The default says a
  // decision is one test and nothing else is evaluated.
  virtual PathTests
  debug_path_tests(Types::EventWrapper& event, CEA::TestCounter& /*counter*/) {
    const size_t decisions = debug_path_length(event);
    return {decisions, decisions, 0};
  }

  // The outcomes of the event type's tree atoms as one bit each, or nullopt.
  virtual std::optional<uint64_t> debug_atom_mask(Types::EventWrapper& /*event*/) {
    return std::nullopt;
  }

  // Walks the type's tree once per recorded mask; returns the total decisions.
  virtual size_t debug_walk_with_masks(Types::UniqueEventTypeId /*event_type*/,
                                       const std::vector<uint64_t>& /*masks*/) {
    return 0;
  }

  // Walks the type's tree once per event with the real atoms; returns the
  // total decisions.
  virtual size_t debug_walk_with_eval(Types::UniqueEventTypeId /*event_type*/,
                                      std::vector<Types::EventWrapper>& /*events*/) {
    return 0;
  }

  // ---- Atom-order search hooks (core_bench --order-search, items 20/57) ----
  // Atom ids below follow the order the type's tree refined its atoms in
  // (the same ids as debug_atom_mask).

  // The type's atoms as to_string(), by id (empty if it has no tree).
  virtual std::vector<std::string>
  debug_atom_order(Types::UniqueEventTypeId /*event_type*/) const {
    return {};
  }

  // How many atoms the type's tree was built from (0 if it has no tree).
  virtual size_t debug_atom_count(Types::UniqueEventTypeId /*event_type*/) const {
    return 0;
  }

  // The ids of the atoms `event` is tested on along its path, in walk order;
  // an equality switch (item 37) is reported as the id of its chain's first
  // atom. Its size equals debug_path_length(event).
  virtual std::vector<size_t> debug_path_atom_ids(Types::EventWrapper& /*event*/) {
    return {};
  }

  // Each atom's cost in ns per call, by id, with the event already in cache
  // (as on a walk past its first test), over `events` (all of the given
  // type), the fastest of `repeats` loops. Empty if the type has no tree.
  virtual std::vector<double>
  debug_time_atoms(Types::UniqueEventTypeId /*event_type*/,
                   std::vector<Types::EventWrapper>& /*events*/,
                   size_t /*repeats*/) {
    return {};
  }
};

}  // namespace CORE::Internal::Optimizations
