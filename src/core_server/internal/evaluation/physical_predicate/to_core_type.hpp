#pragma once
#include <concepts>
#include <cstdint>
#include <ctime>
#include <string_view>

#include "shared/datatypes/value.hpp"

namespace CORE::Internal::CEA {
template <typename T>
struct ToCoreType;

template <>
struct ToCoreType<int64_t> {
  using type = Types::IntValue;
};

template <>
struct ToCoreType<double> {
  using type = Types::DoubleValue;
};

template <>
struct ToCoreType<bool> {
  using type = Types::BoolValue;
};

template <>
struct ToCoreType<std::string_view> {
  using type = Types::StringValue;
};

template <typename T>
  requires(!std::same_as<T, int64_t>) && std::same_as<T, std::time_t>
struct ToCoreType<T> {
  using type = Types::DateValue;
};

}  // namespace CORE::Internal::CEA
