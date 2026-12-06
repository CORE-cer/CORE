#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

#include "cassert"
#include "comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/formula_builder.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/attribute_formula.hpp"
#include "core_server/internal/evaluation/physical_predicate/structural_key.hpp"
#include "physical_predicate.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/profiling/zones.hpp"

namespace CORE::Internal::CEA {

// `attribute <Comp> constant`, with the attribute read at a known position.
//
// ValueType is the type the comparison is made in (and the constant's type);
// LocalType is the type the event stores at that position. They are the same
// on the strongly typed path, which builds this class directly. They can
// differ in the copies EngineSwitches::inline_literal_comparisons makes of
// weakly typed comparisons (backlog item 55, see
// CompareMathExprs::specialize_for): e.g. an integer attribute compared with a
// double literal reads an IntValue and compares it as a double, converting
// exactly as Attribute<ValueType, LocalType>::eval does. A string comparison
// over a stored number is excluded: Attribute formats the number into a
// string there, and such comparisons stay CompareMathExprs.
template <ComparisonType Comp, typename ValueType, typename LocalType = ValueType>
class CompareWithConstant : public PhysicalPredicate {
  static_assert(!std::is_same_v<ValueType, std::string_view>
                  || std::is_same_v<LocalType, std::string_view>,
                "a string comparison must read a stored string");

 private:
  using StoredValueType = std::
    conditional_t<std::is_same_v<ValueType, std::string_view>, std::string, ValueType>;

  size_t pos_to_compare;
  StoredValueType constant_val;

 public:
  CompareWithConstant(uint64_t event_type_id,
                      size_t pos_to_compare,
                      ValueType new_constant_val)
      : PhysicalPredicate(event_type_id),
        pos_to_compare(pos_to_compare),
        constant_val(stored_value(new_constant_val)) {}

  CompareWithConstant(std::set<uint64_t> admissible_event_types,
                      size_t pos_to_compare,
                      ValueType new_constant_val)
      : PhysicalPredicate(admissible_event_types),
        pos_to_compare(pos_to_compare),
        constant_val(stored_value(new_constant_val)) {}

  ~CompareWithConstant() override = default;

  size_t position() const { return pos_to_compare; }

  auto constant() const { return constant_val; }

  bool eval(Types::EventWrapper& event) override {
    CORE_ZONE_FINE("CompareWithConstant::eval()");
    const typename ToCoreType<LocalType>::type&
      attribute_val = event.get_attribute_at_index<typename ToCoreType<LocalType>::type>(
        pos_to_compare);
    // The stored value in the comparison's type: as is when the types agree
    // (always on the strongly typed path), otherwise converted the way
    // Attribute<ValueType, LocalType>::eval converts it.
    const auto& value = [&]() -> decltype(auto) {
      if constexpr (std::is_same_v<ValueType, LocalType>) {
        return (attribute_val.val);  // a reference, no copy (strings)
      } else {
        return static_cast<ValueType>(attribute_val.val);
      }
    }();
    if constexpr (Comp == ComparisonType::EQUALS)
      return value == constant_val;
    else if constexpr (Comp == ComparisonType::GREATER)
      return value > constant_val;
    else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
      return value >= constant_val;
    else if constexpr (Comp == ComparisonType::LESS_EQUALS)
      return value <= constant_val;
    else if constexpr (Comp == ComparisonType::LESS)
      return value < constant_val;
    else if constexpr (Comp == ComparisonType::NOT_EQUALS)
      return value != constant_val;
    else
      assert(false && "Operator() not implemented for some ComparisonType");
  }

  // `attribute <Comp> constant`, for int64_t and double attributes, and for
  // string equality/inequality when the builder models it (see
  // FormulaBuilder::models_string_equality, StringEqualityStrategy). Booleans
  // and dates, and any other comparison on a string (ordering: interned ids
  // carry no lexicographic meaning, so modeling them would be unsound, not just
  // unoptimized), are not modeled (opaque).
  //
  // When the stored type differs (a copy made by inline_literal_comparisons),
  // the attribute is described the way Attribute<ValueType, LocalType>
  // describes it (attribute_formula), so the atom gets the same formula as the
  // CompareMathExprs it replaces.
  std::optional<FormulaBuilder::Handle>
  translate_atom(FormulaBuilder& builder,
                 Types::UniqueEventTypeId event_type) const override {
    if constexpr (!std::is_same_v<ValueType, LocalType>) {
      std::optional<FormulaBuilder::Handle> literal;
      if constexpr (std::is_same_v<ValueType, int64_t>) {
        literal = builder.int_literal(constant_val);
      } else if constexpr (std::is_same_v<ValueType, double>) {
        literal = builder.double_literal(constant_val);  // nullopt when not finite
      }
      if (!literal.has_value()) return std::nullopt;
      std::optional<FormulaBuilder::Handle>
        attribute = attribute_formula<ValueType, LocalType>(builder,
                                                            event_type,
                                                            pos_to_compare);
      if (!attribute.has_value()) return std::nullopt;
      return builder.compare(Comp, *attribute, *literal);
    } else if constexpr (std::is_same_v<ValueType, int64_t>) {
      FormulaBuilder::Handle literal = builder.int_literal(constant_val);
      FormulaBuilder::Handle attribute = builder.int_attribute(event_type, pos_to_compare);
      return builder.compare(Comp, attribute, literal);
    } else if constexpr (std::is_same_v<ValueType, double>) {
      std::optional<FormulaBuilder::Handle> literal = builder.double_literal(constant_val);
      if (!literal.has_value()) return std::nullopt;  // NaN / infinity cannot be modeled
      FormulaBuilder::Handle attribute = builder.double_attribute(event_type,
                                                                  pos_to_compare);
      return builder.compare(Comp, attribute, *literal);
    } else if constexpr (std::is_same_v<ValueType, std::string_view>) {
      if (!builder.models_string_equality()) return std::nullopt;
      if constexpr (Comp != ComparisonType::EQUALS && Comp != ComparisonType::NOT_EQUALS) {
        return std::nullopt;  // ordering on strings is never modeled, see above
      } else {
        FormulaBuilder::Handle attribute = builder.string_attribute(event_type,
                                                                    pos_to_compare);
        FormulaBuilder::Handle literal = builder.string_literal(constant_val);
        return builder.compare(Comp, attribute, literal);
      }
    } else {
      return std::nullopt;
    }
  }

  // Exact identity for merging (see PhysicalPredicate::structural_key()):
  // The position and the exact constant; the class carries the comparison
  // and value type.
  std::optional<std::string> structural_key() const override {
    return StructuralKey::node(*this,
                               {StructuralKey::field(pos_to_compare),
                                StructuralKey::field(constant_val)});
  }

  // `attribute == constant` over integers or strings (backlog item 37, the
  // minterm tree's equality switch); every other comparison and value type
  // (ordering, !=, doubles, booleans) has no equality test. The reader is
  // read_value of this exact instantiation, so two tests share it iff they
  // read and convert the attribute the same way.
  std::optional<EqualityTest> equality_test() const override {
    if constexpr (Comp == ComparisonType::EQUALS && std::is_same_v<ValueType, int64_t>) {
      EqualityTest test;
      test.position = pos_to_compare;
      test.int_reader = &read_value;
      test.int_constant = constant_val;
      return test;
    } else if constexpr (Comp == ComparisonType::EQUALS
                         && std::is_same_v<ValueType, std::string_view>) {
      EqualityTest test;
      test.position = pos_to_compare;
      test.string_reader = &read_value;
      test.string_constant = constant_val;
      return test;
    } else {
      return std::nullopt;
    }
  }

  // The attribute at `position` of `event`, in the comparison's type: what
  // eval() compares with the constant, converted the same way (a copy of
  // eval()'s read, kept separate so eval() itself is unchanged; the equality
  // switch tests check that the two agree). A string is returned as a view of
  // the event's own value, valid while the event is.
  static ValueType read_value(Types::EventWrapper& event, size_t position) {
    const typename ToCoreType<LocalType>::type&
      attribute_val = event.get_attribute_at_index<typename ToCoreType<LocalType>::type>(
        position);
    if constexpr (std::is_same_v<ValueType, LocalType>) {
      return attribute_val.val;
    } else {
      return static_cast<ValueType>(attribute_val.val);
    }
  }

  std::string to_string() const override {
    return "Event[" + std::to_string(pos_to_compare) + "] "
           + std::string(comparison_to_string()) + " " + constant_to_string();
  }

 private:
  static StoredValueType stored_value(ValueType value) {
    if constexpr (std::is_same_v<ValueType, std::string_view>) {
      return std::string(value);
    } else {
      return value;
    }
  }

  std::string constant_to_string() const {
    std::ostringstream stream;
    stream << constant_val;
    return stream.str();
  }

  static std::string_view comparison_to_string() {
    if constexpr (Comp == ComparisonType::EQUALS)
      return "==";
    else if constexpr (Comp == ComparisonType::GREATER)
      return ">";
    else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
      return ">=";
    else if constexpr (Comp == ComparisonType::LESS_EQUALS)
      return "<=";
    else if constexpr (Comp == ComparisonType::LESS)
      return "<";
    else if constexpr (Comp == ComparisonType::NOT_EQUALS)
      return "!=";
    else
      assert(false && "comparison_to_string() not implemented for some ComparisonType");
    return {};
  }
};
}  // namespace CORE::Internal::CEA
