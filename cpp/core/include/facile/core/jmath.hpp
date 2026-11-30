#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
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
[[nodiscard]] inline std::int32_t floor_i32(double v) { return floor_to_int(v); }
[[nodiscard]] inline std::int64_t floor_i64(double v) { return static_cast<std::int64_t>(std::floor(v)); }
inline constexpr double kCollisionEpsilon = 1.0e-7;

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

// Java Math trig/libm passthrough (platform libm; full Java/StrictMath/fdlibm exactness is TODO).
[[nodiscard]] inline double sin(double v) { return std::sin(v); }
[[nodiscard]] inline double cos(double v) { return std::cos(v); }
[[nodiscard]] inline double tan(double v) { return std::tan(v); }
[[nodiscard]] inline double sqrt(double v) { return std::sqrt(v); }
[[nodiscard]] inline double pow(double x, double y) {
  // Java differs: NaN exponent or |x|==1 with infinite exponent => NaN; zero exponent=>1.
  if (std::isnan(y) || (std::abs(x) == 1.0 && std::isinf(y))) return std::numeric_limits<double>::quiet_NaN();
  return std::pow(x, y);
}
[[nodiscard]] inline double exp(double v) { return std::exp(v); }
[[nodiscard]] inline double log(double v) { return std::log(v); }
[[nodiscard]] inline double log10(double v) { return std::log10(v); }
[[nodiscard]] inline double hypot(double x, double y) { return std::hypot(x, y); }
[[nodiscard]] inline double atan2(double y, double x) { return std::atan2(y, x); }
[[nodiscard]] inline double atan(double v) { return std::atan(v); }
[[nodiscard]] inline double asin(double v) { return std::asin(v); }
[[nodiscard]] inline double acos(double v) { return std::acos(v); }
[[nodiscard]] inline double cbrt(double v) { return std::cbrt(v); }

// Positive modulo in [0, b) for b > 0, common in Minecraft coordinate math.
[[nodiscard]] constexpr std::int32_t positive_mod(std::int32_t a, std::int32_t b) {
  auto m = a % b;
  return m < 0 ? m + b : m;
}

} // namespace facile::core::jmath
