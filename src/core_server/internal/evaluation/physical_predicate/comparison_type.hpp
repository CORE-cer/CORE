#pragma once

namespace CORE::Internal::CEA {
enum ComparisonType {
  EQUALS,
  GREATER,
  GREATER_EQUALS,
  LESS_EQUALS,
  LESS,
  NOT_EQUALS,
};

// The comparison with its operands swapped: `a <C> b` holds exactly when
// `b <mirrored(C)> a` does, for integers, strings and IEEE doubles alike (a
// NaN makes both sides false, or both true for NOT_EQUALS).
constexpr ComparisonType mirrored(ComparisonType comparison) {
  switch (comparison) {
    case GREATER:
      return LESS;
    case GREATER_EQUALS:
      return LESS_EQUALS;
    case LESS_EQUALS:
      return GREATER_EQUALS;
    case LESS:
      return GREATER;
    case EQUALS:
    case NOT_EQUALS:
      break;
  }
  return comparison;
}
}  // namespace CORE::Internal::CEA
