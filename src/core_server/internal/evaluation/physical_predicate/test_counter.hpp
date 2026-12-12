#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>

#include "core_server/internal/evaluation/physical_predicate/and_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/not_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/or_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

// Counts the tests the baseline makes on one event (backlog item 39). Debug
// and benchmark only: the engine never uses it.
//
// The baseline evaluates each predicate natively, and its And/Or stop early:
// And at the first false child, Or at the first true one. So the number of
// atoms (non-compound predicates) it actually evaluates depends on the event.
// This class re-evaluates a predicate the same way, child by child, and
// counts every atom it reaches. It mirrors the evaluation code exactly:
//   - AndPredicate::eval and NotPredicate::eval call their children's eval(),
//     with no event-type check;
//   - OrPredicate::eval calls its children through operator(), which returns
//     false, without evaluating anything, for a type the child does not admit;
//   - a top-level predicate goes through operator() (`gated`) or eval(), as the
//     caller says (PredicateEvaluator's plans use either).
// The value it returns is the predicate's own answer; callers check it against
// the real evaluation, so a mismatch shows the mirror has drifted.
//
// It also counts repeats: evaluations of an atom equal to one already
// evaluated on the same event, possibly inside another predicate. "Equal" is
// PhysicalPredicate::structural_key() (exact), or to_string() for a class
// without one. The minterm tree tests such an atom once per event; the
// baseline, or a tree split on whole predicates (backlog item 6), pays again.
class TestCounter {
 public:
  struct Result {
    bool value = false;
    size_t tests = 0;
  };

  // Call before each event: forgets the atoms seen on the previous one.
  void start_event() {
    seen_.clear();
    repeats_ = 0;
  }

  // Evaluates `predicate` on `event` as the baseline does, counting tests.
  Result count(PhysicalPredicate* predicate, Types::EventWrapper& event, bool gated) {
    Result result;
    result.value = visit(predicate, event, gated, result.tests);
    return result;
  }

  // Repeats on the current event, i.e. since the last start_event() (see
  // above). The to_string() fallback prints doubles with 6 decimals, so two
  // atoms without a structural_key that differ only past that would count as
  // one; every class the families use has a key.
  size_t repeats() const { return repeats_; }

 private:
  bool visit(PhysicalPredicate* predicate,
             Types::EventWrapper& event,
             bool gated,
             size_t& tests) {
    if (gated && !predicate->admits_any_event_type
        && !predicate->admissible_event_types.contains(event.get_unique_event_type_id())) {
      return false;  // operator() returns false without evaluating anything
    }
    if (auto* and_predicate = dynamic_cast<AndPredicate*>(predicate)) {
      for (PhysicalPredicate* child : and_predicate->get_children()) {
        if (!visit(child, event, /*gated=*/false, tests)) return false;
      }
      return true;
    }
    if (auto* or_predicate = dynamic_cast<OrPredicate*>(predicate)) {
      for (PhysicalPredicate* child : or_predicate->get_children()) {
        if (visit(child, event, /*gated=*/true, tests)) return true;
      }
      return false;
    }
    if (auto* not_predicate = dynamic_cast<NotPredicate*>(predicate)) {
      return !visit(not_predicate->get_children().front(), event, /*gated=*/false, tests);
    }
    // An atom: one test.
    tests++;
    if (!seen_.insert(key_of(predicate)).second) repeats_++;
    return predicate->eval(event);
  }

  // The identity of an atom, computed once per atom object.
  const std::string& key_of(const PhysicalPredicate* atom) {
    auto it = keys_.find(atom);
    if (it == keys_.end()) {
      std::optional<std::string> key = atom->structural_key();
      it = keys_.emplace(atom, key.has_value() ? "k:" + *key : "s:" + atom->to_string())
             .first;
    }
    return it->second;
  }

  std::unordered_map<const PhysicalPredicate*, std::string> keys_;
  std::set<std::string> seen_;
  size_t repeats_ = 0;
};

}  // namespace CORE::Internal::CEA
