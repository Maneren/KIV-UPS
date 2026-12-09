#pragma once

#include <concepts>
#include <utility>

namespace functional {

template <typename T> struct Constructor {
  template <typename... Args>
    requires std::constructible_from<T, Args...>
  T operator()(Args &&...args) const {
    return T(std::forward<Args>(args)...);
  }
};

constexpr void drop(...) {}

} // namespace functional
