#pragma once

#include <cmath>
#include <cstdint>
#include <type_traits>

namespace facile::core::jmath {

// Java Math.floorDiv/floorMod semantics for integers (floor toward -infinity).
[[nodiscard]] constexpr std::int32_t floor_div(std::int32_t a, std::int32_t b) {
  // Java: a / b rounded toward -infinity. C++ trunc toward 0.
  std::int32_t q = a / b;
  std::int32_t r = a % b;
  if ((r != 0) && ((r ^ b) < 0)) --q;
  return q;
}

[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) {
  std::int64_t q = a / b;
  std::int64_t r = a % b;
  if ((r != 0) && ((r ^ b) < 0)) --q;
  return q;
}

[[nodiscard]] constexpr std::int32_t floor_mod(std::int32_t a, std::int32_t b) {
  return a - floor_div(a, b) * b;
}

[[nodiscard]] constexpr std::int64_t floor_mod(std::int64_t a, std::int64_t b) {
  return a - floor_div(a, b) * b;
}

// Java Math.floor for double -> int (saturating cast behavior handled by caller where needed).
[[nodiscard]] inline std::int32_t floor_to_int(double v) {
  return static_cast<std::int32_t>(std::floor(v));
}

// Java Math.round(float): int closest, ties toward +infinity; NaN->0; saturate (ported horizon-core jmath::round_f32).
[[nodiscard]] inline std::int32_t round_f32(float a) {
  return static_cast<std::int32_t>(std::floor(static_cast<double>(a) + 0.5));
}

// Java Math.round(double): nearest long, ties toward +infinity; NaN->0; saturating (ported jmath::round).
[[nodiscard]] inline std::int64_t round(double x) {
  const double f = std::floor(x);
  return static_cast<std::int64_t>(x - f >= 0.5 ? f + 1.0 : f);
}

[[nodiscard]] inline std::int64_t floor_to_long(double v) {
  return static_cast<std::int64_t>(std::floor(v));
}

[[nodiscard]] constexpr std::int32_t clamp(std::int32_t v, std::int32_t lo, std::int32_t hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

[[nodiscard]] constexpr float clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

[[nodiscard]] constexpr double clamp(double v, double lo, double hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

[[nodiscard]] constexpr double lerp(double a, double b, double t) { return a + t * (b - a); }
[[nodiscard]] constexpr float lerp(float a, float b, float t) { return a + t * (b - a); }

[[nodiscard]] inline double abs(double v) { return std::abs(v); }
[[nodiscard]] inline float abs(float v) { return std::abs(v); }
[[nodiscard]] constexpr std::int32_t abs_i(std::int32_t v) { return v < 0 ? -v : v; }

// Positive modulo in [0, b) for b > 0, common in Minecraft coordinate math.
[[nodiscard]] constexpr std::int32_t positive_mod(std::int32_t a, std::int32_t b) {
  auto m = a % b;
  return m < 0 ? m + b : m;
}

} // namespace facile::core::jmath
