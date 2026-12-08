#pragma once

#include <cstdint>
#include <ctime>
#include <cwchar>
#include <set>
#include <string>
#include <string_view>
#include <tracy/Tracy.hpp>

#include "cassert"
#include "comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/accessor.hpp"
#include "physical_predicate.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "truth_value.hpp"

namespace CORE::Internal::CEA {

template <ComparisonType Comp, typename LeftValueType, typename RightValueType>
class CompareWithAttribute : public PhysicalPredicate {
 private:
  size_t first_pos;
  size_t second_pos;
  Accessor<LeftValueType> left_accessor;
  Accessor<RightValueType> right_accessor;

 public:
  CompareWithAttribute(uint64_t event_type_id,
                       size_t first_pos,
                       size_t second_pos,
                       Accessor<LeftValueType> left_accessor,
                       Accessor<RightValueType> right_accessor)
      : PhysicalPredicate(event_type_id),
        first_pos(first_pos),
        second_pos(second_pos),
        left_accessor(left_accessor),
        right_accessor(right_accessor) {}

  CompareWithAttribute(std::set<uint64_t> admissible_event_types,
                       size_t first_pos,
                       size_t second_pos)
      : PhysicalPredicate(admissible_event_types),
        first_pos(first_pos),
        second_pos(second_pos) {}

  ~CompareWithAttribute() override = default;

  TruthValue eval(Types::EventWrapper& event) override {
    ZoneScopedN("CompareWithAttribute::eval()");
    auto pos1 = left_accessor(event, first_pos);
    auto pos2 = right_accessor(event, second_pos);

    if constexpr (!std::is_same_v<LeftValueType, RightValueType>
                  && (std::is_same_v<LeftValueType, std::string_view>
                      || std::is_same_v<RightValueType, std::string_view>)) {
      return TruthValue::FALSE;  // Cannot compare string with non string.
    } else {
      if (!pos1.has_value() || !pos2.has_value()) {
        return TruthValue::UNKNOWN;
      }
      if constexpr (Comp == ComparisonType::EQUALS)
        return pos1 == pos2 ? TRUE : FALSE;
      else if constexpr (Comp == ComparisonType::GREATER)
        return pos1 > pos2 ? TRUE : FALSE;
      else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
        return pos1 >= pos2 ? TRUE : FALSE;
      else if constexpr (Comp == ComparisonType::LESS_EQUALS)
        return pos1 <= pos2 ? TRUE : FALSE;
      else if constexpr (Comp == ComparisonType::LESS)
        return pos1 < pos2 ? TRUE : FALSE;
      else if constexpr (Comp == ComparisonType::NOT_EQUALS)
        return pos1 != pos2 ? TRUE : FALSE;
      else
        assert(false && "Operator() not implemented for some ComparisonType");
    }
  }

  std::string to_string() const override {
    if constexpr (Comp == ComparisonType::EQUALS)
      return "Event[" + std::to_string(first_pos) + "] == Event["
             + std::to_string(second_pos) + "]";
    else if constexpr (Comp == ComparisonType::GREATER)
      return "Event[" + std::to_string(first_pos) + "] > Event["
             + std::to_string(second_pos) + "]";
    else if constexpr (Comp == ComparisonType::GREATER_EQUALS)
      return "Event[" + std::to_string(first_pos) + "] >= Event["
             + std::to_string(second_pos) + "]";
    else if constexpr (Comp == ComparisonType::LESS_EQUALS)
      return "Event[" + std::to_string(first_pos) + "] <= Event["
             + std::to_string(second_pos) + "]";
    else if constexpr (Comp == ComparisonType::LESS)
      return "Event[" + std::to_string(first_pos) + "] < Event["
             + std::to_string(second_pos) + "]";
    else if constexpr (Comp == ComparisonType::NOT_EQUALS)
      return "Event[" + std::to_string(first_pos) + "] != Event["
             + std::to_string(second_pos) + "]";
    else
      assert(false && "to_string() not implemented for some ComparisonType");
  }
};
}  // namespace CORE::Internal::CEA
