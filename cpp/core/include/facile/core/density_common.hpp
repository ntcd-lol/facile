#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include "facile/core/jmath.hpp"

namespace facile::core::density_detail {

// Java returns 1 for a zero exponent regardless of the base, even a signaling NaN.
[[nodiscard]] inline double java_power(double base, double exponent) {
  if (exponent == 0.0) return 1.0;
  if (std::isnan(exponent) || (std::abs(base) == 1.0 && std::isinf(exponent))) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return jmath::pow(base, exponent);
}

[[nodiscard]] inline float java_min(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b));
  }
  return a <= b ? a : b;
}

[[nodiscard]] inline float java_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b));
  }
  return a >= b ? a : b;
}

[[nodiscard]] inline float density_clamp(float value, float lo, float hi) {
  if (value < lo) return lo;
  return java_min(value, hi);
}

// Rust's wrapping_* on i32: compute in u32, then reinterpret the object representation.
[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

} // namespace facile::core::density_detail
