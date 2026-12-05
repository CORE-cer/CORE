#pragma once
#include <cstdint>
#include <ctime>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>

#include "cassert"
#include "comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/formula_builder.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/literal.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/math_expr.hpp"
#include "core_server/internal/evaluation/physical_predicate/structural_key.hpp"
#include "physical_predicate.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/profiling/zones.hpp"

namespace CORE::Internal::CEA {

template <ComparisonType Comp, typename ValueType>
class CompareMathExprs : public PhysicalPredicate {
 private:
  std::unique_ptr<MathExpr<ValueType>> left;
  std::unique_ptr<MathExpr<ValueType>> right;

 public:
  CompareMathExprs(uint64_t event_type_id,
                   std::unique_ptr<MathExpr<ValueType>>&& left,
                   std::unique_ptr<MathExpr<ValueType>>&& right)
      : PhysicalPredicate(event_type_id), left(std::move(left)), right(std::move(right)) {}

  CompareMathExprs(std::set<uint64_t> admissible_event_types,
                   std::unique_ptr<MathExpr<ValueType>>&& left,
                   std::unique_ptr<MathExpr<ValueType>>&& right)
      : PhysicalPredicate(admissible_event_types),
        left(std::move(left)),
        right(std::move(right)) {}

  ~CompareMathExprs() override = default;

  const MathExpr<ValueType>& left_expr() const { return *left; }

  const MathExpr<ValueType>& right_expr() const { return *right; }

  bool eval(Types::EventWrapper& event) override {
    CORE_ZONE_FINE("CompareMathExprs::eval()");
    // std::cout << to_string() << std::endl;
    if constexpr (Comp == ComparisonType::EQUALS) {
      auto xd1 = left->eval(event);
      auto xd2 = right->eval(event);
      return xd1 == xd2;
    } else if constexpr (Comp == ComparisonType::GREATER)
      return left->eval(event) > right->eval(event);
    else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
      return left->eval(event) >= right->eval(event);
    else if constexpr (Comp == ComparisonType::LESS_EQUALS)
      return left->eval(event) <= right->eval(event);
    else if constexpr (Comp == ComparisonType::LESS)
      return left->eval(event) < right->eval(event);
    else if constexpr (Comp == ComparisonType::NOT_EQUALS)
      return left->eval(event) != right->eval(event);
    else
      assert(false && "Operator() not implemented for some ComparisonType");
  }

  // `math_expr <Comp> math_expr` over int64_t or double, or string equality/
  // inequality (this is how weakly typed string equality reaches the builder:
  // the weak CEQL visitor always builds CompareMathExprs, never
  // CompareWithConstant, regardless of value type - see
  // CEQLWeaklyTypedPredicateToCEAPredicate). If either side cannot be
  // translated (division, double arithmetic, a string the builder does not
  // model, ...) the whole atom is opaque. This method does not itself ask
  // models_string_equality(): it is a pure combinator, exactly like the
  // numeric branch - when string equality is not modeled, left/right already
  // decline on their own (Literal, NonStronglyTypedAttribute) and that nullopt
  // propagates here unchanged.
  std::optional<FormulaBuilder::Handle>
  translate_atom(FormulaBuilder& builder,
                 Types::UniqueEventTypeId event_type) const override {
    constexpr bool kNumeric = std::is_same_v<ValueType, int64_t>
                              || std::is_same_v<ValueType, double>;
    // Ordering on strings is never modeled (5.4): interned ids carry no
    // lexicographic meaning, so this guard is load-bearing for soundness, not
    // just unoptimized - CEQL's type-checker does not forbid writing one.
    constexpr bool kStringEquality = std::is_same_v<ValueType, std::string_view>
                                     && (Comp == ComparisonType::EQUALS
                                         || Comp == ComparisonType::NOT_EQUALS);
    if constexpr (kNumeric || kStringEquality) {
      std::optional<FormulaBuilder::Handle> left_formula = left->translate(builder,
                                                                           event_type);
      std::optional<FormulaBuilder::Handle> right_formula = right->translate(builder,
                                                                             event_type);
      if (!left_formula || !right_formula) return std::nullopt;
      return builder.compare(Comp, *left_formula, *right_formula);
    } else {
      return std::nullopt;
    }
  }

  // Exact identity for merging (see PhysicalPredicate::structural_key()):
  // Both sides, in order; the class carries the comparison and value type.
  std::optional<std::string> structural_key() const override {
    return StructuralKey::node(*this, {left->structural_key(), right->structural_key()});
  }

  // Both sides specialized (see PhysicalPredicate::specialize_for).
  //
  // With options.literal_comparisons (backlog item 55), a comparison whose
  // sides, once specialized, are an attribute read by position and a literal,
  // in either order, becomes a CompareWithConstant instead: the attribute's
  // position and stored type and the literal's value are taken from the
  // specialized sides, so the copy reads and converts exactly what they did.
  // A literal on the left mirrors the operator (`5 < x` is `x > 5`). This is
  // the class the strongly typed path builds for the same shape; per test it
  // makes one virtual call (its eval) instead of three (this eval, the
  // attribute's and the literal's).
  std::unique_ptr<PhysicalPredicate>
  specialize_for(Types::UniqueEventTypeId event_type,
                 const SpecializeOptions& options) const override {
    std::unique_ptr<MathExpr<ValueType>> left_copy = left->specialize_for(event_type);
    std::unique_ptr<MathExpr<ValueType>> right_copy = right->specialize_for(event_type);
    if (options.literal_comparisons) {
      if (auto inlined = literal_comparison<Comp>(*left_copy, *right_copy)) {
        return admitting_the_same(std::move(inlined));
      }
      if (auto inlined = literal_comparison<mirrored(Comp)>(*right_copy, *left_copy)) {
        return admitting_the_same(std::move(inlined));
      }
    }
    return admitting_the_same(
      std::make_unique<CompareMathExprs<Comp, ValueType>>(admissible_event_types,
                                                          std::move(left_copy),
                                                          std::move(right_copy)));
  }

  std::string to_string() const override {
    if constexpr (Comp == ComparisonType::EQUALS)
      return left->to_string() + "==" + right->to_string();
    else if constexpr (Comp == ComparisonType::GREATER)
      return left->to_string() + ">" + right->to_string();
    else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
      return left->to_string() + ">=" + right->to_string();
    else if constexpr (Comp == ComparisonType::LESS_EQUALS)
      return left->to_string() + "<=" + right->to_string();
    else if constexpr (Comp == ComparisonType::LESS)
      return left->to_string() + "<" + right->to_string();
    else if constexpr (Comp == ComparisonType::NOT_EQUALS)
      return left->to_string() + "!=" + right->to_string();
    else
      assert(false && "to_string() not implemented for some ComparisonType");
  }

 private:
  // `attribute <C> literal` as a CompareWithConstant, when `attribute` is an
  // Attribute (read by position) and `literal` a Literal; nullptr otherwise.
  // The attribute's stored type is found by trying each one a specialized
  // attribute can have (see NonStronglyTypedAttribute::specialize_for); this
  // runs once per predicate and event type, when the evaluator is built.
  template <ComparisonType C>
  std::unique_ptr<PhysicalPredicate>
  literal_comparison(const MathExpr<ValueType>& attribute,
                     const MathExpr<ValueType>& literal) const {
    const auto* constant = dynamic_cast<const Literal<ValueType>*>(&literal);
    if (constant == nullptr) return nullptr;
    std::unique_ptr<PhysicalPredicate> result;
    auto try_stored_type = [&]<typename LocalType>() {
      // Strings pair only with strings: a string comparison over a stored
      // number formats the number into a string (Attribute::eval) and stays a
      // CompareMathExprs, and a stored string never becomes a number
      // (NonStronglyTypedAttribute::specialize_for keeps that one weak).
      if constexpr (std::is_same_v<ValueType, std::string_view>
                    == std::is_same_v<LocalType, std::string_view>) {
        if (result != nullptr) return;
        const auto* read = dynamic_cast<const Attribute<ValueType, LocalType>*>(
          &attribute);
        if (read == nullptr) return;
        result = std::make_unique<CompareWithConstant<C, ValueType, LocalType>>(
          admissible_event_types, read->pos, ValueType(constant->val));
      }
    };
    try_stored_type.template operator()<int64_t>();
    try_stored_type.template operator()<double>();
    try_stored_type.template operator()<bool>();
    try_stored_type.template operator()<std::string_view>();
    if constexpr (!std::is_same_v<std::time_t, int64_t>) {
      try_stored_type.template operator()<std::time_t>();
    }
    return result;
  }
};
}  // namespace CORE::Internal::CEA
