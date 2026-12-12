#pragma once

#include <cstddef>
#include <functional>
#include <optional>

#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::CEA {

template <typename T>
class AttributeAccessor {
 public:
  static std::optional<std::reference_wrapper<const T>>
  get(Types::EventWrapper& event, size_t attribute_index) {
    return event.get_attribute_at_index(attribute_index);
  }
};

template <typename T>
class OptionalAttributeAccessor {
 public:
  static std::optional<std::reference_wrapper<const T>>
  get(Types::EventWrapper& event, size_t attribute_index) {
    const Types::Value* tmp = event.get_attribute_at_index(attribute_index);
    const Types::OptionalValue* optional_attr = dynamic_cast<const Types::OptionalValue*>(
      tmp);

    // Not optional
    if (optional_attr == nullptr) {
      const T* value = dynamic_cast<const T*>(tmp);
      return std::cref(*value);
    }

    // Optional empty
    if (optional_attr->val == nullptr) {
      return std::nullopt;
    }

    // Optional not empty
    const T* value = dynamic_cast<const T*>(optional_attr->val.get());
    return std::cref(*value);
  }
};
}  // namespace CORE::Internal::CEA
