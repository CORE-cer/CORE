#pragma once

#include <memory>
#include <optional>
#include <string>

#include "core_server/internal/evaluation/physical_predicate/formula_builder.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

template <typename Type>
class MathExpr {
 public:
  virtual std::unique_ptr<MathExpr<Type>> clone() const = 0;
  virtual ~MathExpr() = default;
  virtual Type eval(Types::EventWrapper&) = 0;
  virtual std::string to_string() const = 0;

  // This expression as a formula (see FormulaBuilder), or nullopt if it cannot
  // be described exactly, which keeps the atom that contains it opaque. The
  // default is "cannot": only the node types whose C++ semantics match the
  // solver's override it (see FormulaBuilder for the rules).
  virtual std::optional<FormulaBuilder::Handle>
  translate(FormulaBuilder& /*builder*/, Types::UniqueEventTypeId /*event_type*/) const {
    return std::nullopt;
  }

  // An exact description of what eval() computes, or nullopt if this node has
  // none (the default), which keeps any predicate containing it from being
  // merged. See PhysicalPredicate::structural_key() and structural_key.hpp.
  virtual std::optional<std::string> structural_key() const { return std::nullopt; }

  // A copy of this expression for events of `event_type` only, computing
  // exactly the same value for them, in which every weakly typed attribute
  // whose position and stored type can be resolved is read directly instead of
  // being looked up by name on every event (EngineSwitches::
  // specialize_weak_attributes, backlog item 8). Never null. The default, a
  // plain copy, is right for every node that holds no other expression and is
  // not itself a weakly typed attribute.
  virtual std::unique_ptr<MathExpr<Type>>
  specialize_for(Types::UniqueEventTypeId /*event_type*/) const {
    return clone();
  }
};
}  // namespace CORE::Internal::CEA
