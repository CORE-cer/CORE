#pragma once
#include <cassert>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "core_server/internal/evaluation/physical_predicate/math_expr/binary_math_expr.hpp"
#include "math_expr.hpp"

namespace CORE::Internal::CEA {

template <typename Type>
class Modulo : public BinaryMathExpr<Type> {
 public:
  virtual ~Modulo() = default;

  Modulo(std::unique_ptr<MathExpr<Type>>&& left, std::unique_ptr<MathExpr<Type>>&& right)
      : BinaryMathExpr<Type>(std::move(left), std::move(right)) {}

  std::unique_ptr<MathExpr<Type>> clone() const override {
    return std::make_unique<Modulo<Type>>(this->left->clone(), this->right->clone());
  }

  std::optional<Type> compute(Type left_value, Type right_value) override {
    if constexpr (!std::is_arithmetic<Type>::value) {
      assert(false && "Modulo is only valid for arithmetic vals");
      throw std::logic_error("Modulo is only valid for arithmetic vals");
    } else if constexpr (std::is_same_v<Type, double>) {
      throw std::runtime_error("Cannot eval a modulo on double types");
    } else {
      return left_value % right_value;
    }
  }

  std::string to_string() const override {
    return "(" + this->left->to_string() + " % " + this->right->to_string() + ")";
  }
};
}  // namespace CORE::Internal::CEA
