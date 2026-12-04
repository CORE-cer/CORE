#pragma once

#include <memory>
#include <optional>

#include "core_server/internal/evaluation/physical_predicate/math_expr/math_expr.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

template <typename Type>
class BinaryMathExpr : public MathExpr<Type> {
 protected:
  std::unique_ptr<MathExpr<Type>> left;
  std::unique_ptr<MathExpr<Type>> right;

  virtual std::optional<Type> compute(Type left_result, Type right_result) = 0;

 public:
  BinaryMathExpr(std::unique_ptr<MathExpr<Type>> left,
                 std::unique_ptr<MathExpr<Type>> right)
      : left(std::move(left)), right(std::move(right)) {}

  virtual std::optional<Type> eval(Types::EventWrapper& event) override {
    auto left_value = left->eval(event);
    auto right_value = right->eval(event);
    if (!left_value.has_value() || !right_value.has_value()) {
      return std::nullopt;
    }
    return compute(left_value.value(), right_value.value());
  };
};
}  // namespace CORE::Internal::CEA
