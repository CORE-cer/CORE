#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/formula_builder.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

// How specialize_for builds its per-type copy. The default (every field off)
// is the copy of backlog item 8: the same classes, with weakly typed
// attributes read at their resolved position.
struct SpecializeOptions {
  // Backlog item 55 (EngineSwitches::inline_literal_comparisons). A
  // comparison between an attribute read by position and a literal becomes a
  // CompareWithConstant: one virtual call per test with the literal stored
  // inline, instead of CompareMathExprs' three (the comparison, the attribute
  // and the literal, each through its own virtual eval).
  bool literal_comparisons = false;
};

// What an atom of the form `attribute == constant` compares, for the minterm
// tree's equality switch (backlog item 37): a chain of such tests on the same
// attribute, each against a different constant, is replaced while walking by
// one table lookup. Only integer and string equalities are described; their
// `==` is an equivalence (unlike doubles, with NaN), which is what makes a
// lookup give the same answer as the chain of tests.
struct EqualityTest {
  // Read the compared attribute of an event exactly as the atom's eval() does,
  // converted to the comparison's type. Exactly one of the two is set. Two
  // tests compare the same attribute in the same way iff they have the same
  // position and the same reader.
  using IntReader = int64_t (*)(Types::EventWrapper& event, size_t position);
  using StringReader = std::string_view (*)(Types::EventWrapper& event, size_t position);

  size_t position = 0;
  IntReader int_reader = nullptr;
  StringReader string_reader = nullptr;
  int64_t int_constant = 0;     // When int_reader is set.
  std::string string_constant;  // When string_reader is set.

  bool is_string() const { return string_reader != nullptr; }

  // True if `other` reads the same attribute the same way (its constant may
  // differ): the condition for two tests to share one switch.
  bool same_attribute(const EqualityTest& other) const {
    return position == other.position && int_reader == other.int_reader
           && string_reader == other.string_reader;
  }

  // True if both tests also compare against the same constant.
  bool same_constant(const EqualityTest& other) const {
    return is_string() ? string_constant == other.string_constant
                       : int_constant == other.int_constant;
  }
};

class PhysicalPredicate {
 public:
  virtual ~PhysicalPredicate() = default;

  std::set<Types::UniqueEventTypeId> admissible_event_types;

  bool admits_any_event_type = false;

  PhysicalPredicate(Types::UniqueEventTypeId event_type_id)
      : admissible_event_types({event_type_id}) {}

  PhysicalPredicate(std::set<uint64_t> admissible_event_types)
      : admissible_event_types(admissible_event_types) {}

  PhysicalPredicate() : admits_any_event_type(true) {}

  bool operator()(Types::EventWrapper& event) {
    // admits_any_event_type is second in the condition because it is rare
    // that the operator() will be used on such a type.
    Types::UniqueEventTypeId unique_event_id = event.get_unique_event_type_id();
    if (admissible_event_types.contains(unique_event_id) || admits_any_event_type) {
      bool event_eval = eval(event);
      return event_eval;
    }
    return false;
  }

  virtual bool eval(Types::EventWrapper& event_wrapper) = 0;

  // Distinguishes compound boolean-combinator nodes (And/Or/Not) from atomic
  // leaf predicates, for traversals that need to reach the atoms (e.g. the
  // minterm-tree optimization) without a full visitor per templated leaf type.
  virtual bool is_compound() const { return false; }

  virtual std::vector<PhysicalPredicate*> get_children() const { return {}; }

  // ---- Translation to a logical formula ------------------------------------
  // Used by the optional minterm-tree optimization to reason about how
  // predicates relate to each other. None of this is used when evaluating
  // events, and it does not depend on any solver: the formula is built through
  // the abstract FormulaBuilder.

  // The formula that is true exactly when evaluating this predicate on an event
  // of `event_type` returns true. It mirrors how the predicate is evaluated:
  //   - `gated` says whether evaluation goes through operator(), which returns
  //     false for event types this predicate does not admit. The top-level
  //     predicate and the children of an Or are gated; the children of an
  //     And/Not are evaluated with eval() and are not. Getting this wrong would
  //     make the formula true for events the baseline evaluates to false.
  FormulaBuilder::Handle translate(FormulaBuilder& builder,
                                   Types::UniqueEventTypeId event_type,
                                   bool gated = true) const {
    if (gated && !admits_any_event_type && !admissible_event_types.contains(event_type)) {
      return builder.constant_false();
    }
    return translate_ungated(builder, event_type);
  }

  // The formula for evaluating this predicate directly with eval(). Compound
  // predicates (And/Or/Not) combine their children's formulas; every other
  // predicate is an atom, which the builder resolves through translate_atom.
  virtual FormulaBuilder::Handle
  translate_ungated(FormulaBuilder& builder, Types::UniqueEventTypeId event_type) const {
    return builder.atom(*this, event_type);
  }

  // An atom's own formula, or nullopt if it cannot be described exactly (regex,
  // strings, unsupported arithmetic, ...). Such an atom stays "opaque": it is
  // still evaluated natively at runtime, the solver just knows nothing about it.
  // Called by the builder from FormulaBuilder::atom.
  virtual std::optional<FormulaBuilder::Handle>
  translate_atom(FormulaBuilder& /*builder*/,
                 Types::UniqueEventTypeId /*event_type*/) const {
    return std::nullopt;
  }

  std::string complete_info_string() const {
    std::string out = "admits any event type: " + std::to_string(admits_any_event_type)
                      + "\n" + " admissible event types:";
    for (auto& event_type : admissible_event_types) {
      out += " " + std::to_string(event_type);
    }
    out += "\n repr: ";
    return out + to_string();
  }

  virtual std::string to_string() const = 0;

  // An exact description of what eval() computes for an event of a type this
  // predicate admits: two predicates with equal keys always give the same
  // answer on the same event. Unlike to_string() (which is for people and
  // loses precision, e.g. doubles printed with 6 decimals), it encodes every
  // field eval() reads without loss; see structural_key.hpp.
  //
  // Used by the minterm tree to give structurally identical opaque atoms one
  // shared Z3 boolean (backlog item 33, OpaqueAtomMergingStrategy). nullopt
  // (the default) means "never merge this predicate with another": a class
  // opts in by overriding this, and leaving it out is always safe.
  virtual std::optional<std::string> structural_key() const { return std::nullopt; }

  // The value this predicate has for EVERY event of `event_type`, when it
  // depends only on the event's type and on nothing else (no attribute); nullopt
  // otherwise, which is the default and always safe. When it has a value, it
  // must be exactly what operator() returns for any event of that type.
  //
  // Used by EngineSwitches::fold_type_checks (backlog item 18): such a
  // predicate is evaluated once per event type when the query is built instead
  // of on every event. Overridden by CheckStreamTypePredicate and
  // CheckEventNamePredicate.
  virtual std::optional<bool>
  value_for_event_type(Types::UniqueEventTypeId /*event_type*/) const {
    return std::nullopt;
  }

  // A copy of this predicate for events of `event_type` only, giving exactly
  // the same answer for them (through eval() and through operator()), in which
  // weakly typed attributes are read at their resolved position instead of
  // being looked up by name on every event. nullptr, the default, means "no
  // such copy, use the original", and is always safe.
  //
  // Used by EngineSwitches::specialize_weak_attributes (backlog item 8). The
  // copy admits exactly the event types the original does. It must not be
  // given events of any other type: attributes were resolved for this one.
  // `options` may make the copy a different, cheaper class computing the same
  // answer (see SpecializeOptions); predicates that combine others pass it on
  // to their children.
  virtual std::unique_ptr<PhysicalPredicate>
  specialize_for(Types::UniqueEventTypeId /*event_type*/,
                 const SpecializeOptions& /*options*/) const {
    return nullptr;
  }

  // If this predicate's eval() is exactly `attribute == constant` over an
  // integer or a string attribute read at a known position, that test;
  // nullopt otherwise, which is the default and always safe (the atom is then
  // never part of an equality switch). Overridden by CompareWithConstant.
  // Used by the minterm tree's equality switch (backlog item 37); never called
  // while events are evaluated.
  virtual std::optional<EqualityTest> equality_test() const { return std::nullopt; }

 protected:
  // For specialize_for: makes `copy` admit exactly what this predicate admits.
  std::unique_ptr<PhysicalPredicate>
  admitting_the_same(std::unique_ptr<PhysicalPredicate> copy) const {
    copy->admissible_event_types = admissible_event_types;
    copy->admits_any_event_type = admits_any_event_type;
    return copy;
  }

  // For specialize_for of the predicates that combine others: the children
  // specialized one by one, or nullopt if one has no specialized copy (then
  // the whole predicate has none).
  static std::optional<std::vector<std::unique_ptr<PhysicalPredicate>>>
  specialize_all(const std::vector<std::unique_ptr<PhysicalPredicate>>& children,
                 Types::UniqueEventTypeId event_type,
                 const SpecializeOptions& options,
                 bool drop_not_admitting) {
    std::vector<std::unique_ptr<PhysicalPredicate>> copies;
    copies.reserve(children.size());
    for (const auto& child : children) {
      if (drop_not_admitting && !child->admits_any_event_type
          && !child->admissible_event_types.contains(event_type)) {
        continue;
      }
      std::unique_ptr<PhysicalPredicate> copy = child->specialize_for(event_type, options);
      if (copy == nullptr) return std::nullopt;
      copies.push_back(std::move(copy));
    }
    return copies;
  }
};
}  // namespace CORE::Internal::CEA
