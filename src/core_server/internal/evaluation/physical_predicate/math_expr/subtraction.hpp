#pragma once
#include <cassert>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "core_server/internal/evaluation/physical_predicate/formula_builder.hpp"
#include "core_server/internal/evaluation/physical_predicate/structural_key.hpp"
#include "math_expr.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

template <typename Type>
class Subtraction : public MathExpr<Type> {
 public:
  std::unique_ptr<MathExpr<Type>> left;
  std::unique_ptr<MathExpr<Type>> right;
  virtual ~Subtraction() = default;

  Subtraction(std::unique_ptr<MathExpr<Type>>&& left,
              std::unique_ptr<MathExpr<Type>>&& right)
      : left(std::move(left)), right(std::move(right)) {}

  std::unique_ptr<MathExpr<Type>> clone() const override {
    return std::make_unique<Subtraction<Type>>(left->clone(), right->clone());
  }

  Type eval(Types::EventWrapper& event) override {
    if constexpr (!std::is_arithmetic<Type>::value) {
      assert(false && "Minus is only valid for arithmetic vals");
      throw std::logic_error("Minus is only valid for arithmetic vals");
    } else
      return left->eval(event) - right->eval(event);
  }

  // Only int64_t arithmetic is translated (see Addition).
  std::optional<FormulaBuilder::Handle>
  translate(FormulaBuilder& builder, Types::UniqueEventTypeId event_type) const override {
    if constexpr (std::is_same_v<Type, int64_t>) {
      std::optional<FormulaBuilder::Handle> left_formula = left->translate(builder,
                                                                           event_type);
      std::optional<FormulaBuilder::Handle> right_formula = right->translate(builder,
                                                                             event_type);
      if (!left_formula || !right_formula) return std::nullopt;
      return builder.sub(*left_formula, *right_formula);
    } else {
      return std::nullopt;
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
    return std::make_unique<Subtraction<Type>>(left->specialize_for(event_type),
                                               right->specialize_for(event_type));
  }

  std::string to_string() const override {
    return "(" + left->to_string() + " - " + right->to_string() + ")";
  }
};
}  // namespace CORE::Internal::CEA
