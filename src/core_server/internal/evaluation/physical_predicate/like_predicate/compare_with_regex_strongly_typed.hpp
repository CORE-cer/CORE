#pragma once

#include <re2/re2.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core_server/internal/evaluation/physical_predicate/accessor.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/truth_value.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {
class CompareWithRegexStronglyTyped : public PhysicalPredicate {
 private:
  size_t pos_to_compare;
  std::string regex_string;
  re2::RE2 regex_compiled;
  Accessor<std::string_view> accessor;

 public:
  CompareWithRegexStronglyTyped(uint64_t event_type_id,
                                size_t pos_to_compare,
                                std::string&& regex,
                                Accessor<std::string_view> accessor)
      : PhysicalPredicate(event_type_id),
        pos_to_compare(pos_to_compare),
        regex_string(std::move(regex)),
        regex_compiled(regex_string),
        accessor(accessor) {}

  ~CompareWithRegexStronglyTyped() override = default;

  TruthValue eval(Types::EventWrapper& event) override {
    auto attribute_val = accessor(event, pos_to_compare);
    if (!attribute_val.has_value()) {
      return TruthValue::UNKNOWN;
    }
    return re2::RE2::PartialMatch(attribute_val.value(), regex_compiled)
             ? TruthValue::TRUE
             : TruthValue::FALSE;
  }

  std::string to_string() const override {
    return "Event[" + std::to_string(pos_to_compare) + "] (regex match) "
           + regex_string.data();
  }
};
}  // namespace CORE::Internal::CEA
