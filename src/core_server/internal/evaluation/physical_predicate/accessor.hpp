#pragma once

#include <cstddef>
#include <optional>

#include "core_server/internal/evaluation/physical_predicate/to_core_type.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::CEA {

template <typename T>
using Accessor = std::optional<T> (*)(Types::EventWrapper&, size_t);

template <typename T>
class AttributeAccessor {
 public:
  static std::optional<T> get(Types::EventWrapper& event, size_t attribute_index) {
    auto tmp = event.get_attribute_at_index(attribute_index);
    const auto* value = dynamic_cast<const typename ToCoreType<T>::type*>(tmp);
    if (!value) {
      return std::nullopt;
    }
    return value->val;
  }
};

template <typename T>
class OptionalAttributeAccessor {
 public:
  static std::optional<T> get(Types::EventWrapper& event, size_t attribute_index) {
    const Types::Value* tmp = event.get_attribute_at_index(attribute_index);
    auto* optional_attr = dynamic_cast<const Types::OptionalValue*>(tmp);

    // Not optional
    if (optional_attr == nullptr) {
      const auto* value = dynamic_cast<const typename ToCoreType<T>::type*>(tmp);
      if (value == nullptr) {
        return std::nullopt;
      }
      return value->val;
    }

    // Optional empty
    if (optional_attr->val == nullptr) {
      return std::nullopt;
    }

    // Optional not empty
    const auto* value = dynamic_cast<const typename ToCoreType<T>::type*>(
      optional_attr->val.get());
    if (value == nullptr) {
      return std::nullopt;
    }
    return value->val;
  }
};
}  // namespace CORE::Internal::CEA
