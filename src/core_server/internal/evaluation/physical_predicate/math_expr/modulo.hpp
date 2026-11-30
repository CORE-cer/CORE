#pragma once
#include <cassert>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "core_server/internal/evaluation/physical_predicate/structural_key.hpp"
#include "math_expr.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

template <typename Type>
class Modulo : public MathExpr<Type> {
 public:
  std::unique_ptr<MathExpr<Type>> left;
  std::unique_ptr<MathExpr<Type>> right;
  virtual ~Modulo() = default;

  Modulo(std::unique_ptr<MathExpr<Type>>&& left, std::unique_ptr<MathExpr<Type>>&& right)
      : left(std::move(left)), right(std::move(right)) {}

  std::unique_ptr<MathExpr<Type>> clone() const override {
    return std::make_unique<Modulo<Type>>(left->clone(), right->clone());
  }

  Type eval(Types::EventWrapper& event) override {
    if constexpr (!std::is_arithmetic<Type>::value) {
      assert(false && "Modulo is only valid for arithmetic vals");
      throw std::logic_error("Modulo is only valid for arithmetic vals");
    } else if constexpr (std::is_same_v<Type, double>) {
      throw std::runtime_error("Cannot eval a modulo on double types");
    } else {
      return left->eval(event) % right->eval(event);
    }
  }

  // Exact identity for merging (see PhysicalPredicate::structural_key()):
  // Both operands, in order.
  std::optional<std::string> structural_key() const override {
    return StructuralKey::node(*this, {left->structural_key(), right->structural_key()});
  }

  // Both operands specialized (see MathExpr::specialize_for).
  std::unique_ptr<MathExpr<Type>>
  specialize_for(Types::UniqueEventTypeId event_type) const override {
    return std::make_unique<Modulo<Type>>(left->specialize_for(event_type),
                                          right->specialize_for(event_type));
  }

  std::string to_string() const override {
    return "(" + left->to_string() + " % " + right->to_string() + ")";
  }
};
}  // namespace CORE::Internal::CEA
