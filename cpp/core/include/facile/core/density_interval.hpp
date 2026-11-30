#pragma once

#include "facile/core/jmath.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <variant>

namespace facile::core {

enum class IntervalError {
  NanBound,
  InvertedBounds,
  EmptyInput,
  NanMappedBound,
};

[[nodiscard]] inline std::string_view to_string(IntervalError error) {
  switch (error) {
    case IntervalError::NanBound: return "interval endpoint is NaN";
    case IntervalError::InvertedBounds: return "interval endpoints are reversed";
    case IntervalError::EmptyInput: return "at least one interval is required";
    case IntervalError::NanMappedBound: return "monotonic range operator produced NaN";
  }
  return "";
}

// Defined after Interval so the result type never instantiates on an incomplete Interval.
class IntervalResult;

namespace density_interval_detail {

inline constexpr float kInfinity = std::numeric_limits<float>::infinity();
inline constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

// Java's Float.compare/min/max treat signed zeros by bit pattern, not by value.
[[nodiscard]] inline float java_min(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return kNan;
  if (a == 0.0f && b == 0.0f) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b));
  }
  return a <= b ? a : b;
}

[[nodiscard]] inline float java_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return kNan;
  if (a == 0.0f && b == 0.0f) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b));
  }
  return a >= b ? a : b;
}

// Native libm can propagate a signaling NaN base for exponent zero; Java returns one.
[[nodiscard]] inline double java_power(double base, double exponent) {
  if (exponent == 0.0) return 1.0;
  if (std::isnan(exponent) || (std::abs(base) == 1.0 && std::isinf(exponent))) return kNan;
  return jmath::pow(base, exponent);
}

[[nodiscard]] inline float java_power_f32(float base, float exponent) {
  return static_cast<float>(java_power(static_cast<double>(base), static_cast<double>(exponent)));
}

[[nodiscard]] inline float mul_bound(float a, float b) { return (a == 0.0f || b == 0.0f) ? 0.0f : a * b; }

[[nodiscard]] inline float lerp_infinite_bound(float alpha, float first, float second) {
  const float a = mul_bound(1.0f - alpha, first);
  const float b = mul_bound(alpha, second);
  if (std::isinf(a) && std::isinf(b)) {
    if (alpha <= 0.0f) return second > first ? -kInfinity : kInfinity;
    if (alpha >= 1.0f) return second > first ? kInfinity : -kInfinity;
    return kNan;
  }
  return a + b;
}

} // namespace density_interval_detail

class Interval {
 public:
  using Result = IntervalResult;

  // Defined after the class: a constexpr data member of the class's own type
  // cannot be initialized while the class is still incomplete.
  static const Interval NAI;
  static const Interval INFINITE;

  // Rust's `new` is renamed because `new` is a C++ keyword.
  [[nodiscard]] static Result make(float lo, float hi);
  [[nodiscard]] static Result symmetric(float value);
  [[nodiscard]] static Result exact(float value);

  [[nodiscard]] float min() const noexcept;
  [[nodiscard]] float max() const noexcept;
  [[nodiscard]] bool is_nai() const noexcept;
  [[nodiscard]] bool contains(float value) const noexcept;
  [[nodiscard]] bool intersects(Interval other) const noexcept;

  // Deliberately unlike Rust's Hash: two NAIs compare equal, signed zeros compare equal.
  [[nodiscard]] bool operator==(const Interval& other) const noexcept;
  [[nodiscard]] std::int32_t java_hash_code() const noexcept;

  [[nodiscard]] static Interval encapsulating_values(float a, float b);
  [[nodiscard]] static Result encapsulating(std::span<const Interval> intervals);
  [[nodiscard]] static Result encapsulating(std::initializer_list<Interval> intervals);

  [[nodiscard]] Interval add_range(Interval right) const;
  [[nodiscard]] Interval subtract_range(Interval right) const;
  [[nodiscard]] Interval multiply_range(Interval right) const;
  [[nodiscard]] Interval reciprocal() const;
  [[nodiscard]] Interval divide_range(Interval right) const;
  [[nodiscard]] Interval minimum(Interval right) const;
  [[nodiscard]] Interval maximum(Interval right) const;
  [[nodiscard]] Result clamp(float lo, float hi) const;
  [[nodiscard]] Interval abs() const;
  [[nodiscard]] Interval square() const;
  [[nodiscard]] Result log() const;
  [[nodiscard]] Interval power(Interval exponent) const;

  template <typename F>
  [[nodiscard]] Result map_monotonic(F transform) const;

  [[nodiscard]] Interval lerp_ranges(Interval first, Interval second) const;
  [[nodiscard]] Interval lerp_values(float first, float second) const;
  [[nodiscard]] Interval sign() const;

 private:
  constexpr Interval(float lo, float hi) noexcept : lo_(lo), hi_(hi) {}

  // The Rust source unwraps here: these bounds are ordered by construction.
  [[nodiscard]] static Interval checked_bounds(float lo, float hi);
  [[nodiscard]] static Interval arithmetic_bounds(float lo, float hi);

  template <typename F>
  [[nodiscard]] Interval even_bounds(F transform) const;

  [[nodiscard]] Interval including_value(float value) const;
  [[nodiscard]] static Interval power_base(float base, Interval exponent);

  float lo_;
  float hi_;
};

inline const Interval Interval::NAI{density_interval_detail::kNan, density_interval_detail::kNan};
inline const Interval Interval::INFINITE{-density_interval_detail::kInfinity,
                                         density_interval_detail::kInfinity};

class IntervalResult {
 public:
  IntervalResult(Interval value) : storage_(std::move(value)) {}
  IntervalResult(IntervalError error) : storage_(std::move(error)) {}

  [[nodiscard]] bool has_value() const noexcept { return std::holds_alternative<Interval>(storage_); }
  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

  // Like Rust's unwrap: accessing the wrong alternative throws.
  [[nodiscard]] Interval& value() {
    if (!has_value()) throw std::logic_error("interval result has no value");
    return std::get<Interval>(storage_);
  }
  [[nodiscard]] const Interval& value() const {
    if (!has_value()) throw std::logic_error("interval result has no value");
    return std::get<Interval>(storage_);
  }
  [[nodiscard]] IntervalError& error() {
    if (has_value()) throw std::logic_error("interval result has no error");
    return std::get<IntervalError>(storage_);
  }
  [[nodiscard]] const IntervalError& error() const {
    if (has_value()) throw std::logic_error("interval result has no error");
    return std::get<IntervalError>(storage_);
  }

  [[nodiscard]] Interval* operator->() { return &value(); }
  [[nodiscard]] const Interval* operator->() const { return &value(); }
  [[nodiscard]] Interval& operator*() { return value(); }
  [[nodiscard]] const Interval& operator*() const { return value(); }

  [[nodiscard]] friend bool operator==(const IntervalResult& result, const Interval& value) {
    return result.has_value() && result.value() == value;
  }
  [[nodiscard]] friend bool operator!=(const IntervalResult& result, const Interval& value) {
    return !(result == value);
  }

  [[nodiscard]] friend bool operator==(const IntervalResult& result, IntervalError error) {
    return !result.has_value() && result.error() == error;
  }
  [[nodiscard]] friend bool operator!=(const IntervalResult& result, IntervalError error) {
    return !(result == error);
  }

  [[nodiscard]] friend bool operator==(const IntervalResult& lhs, const IntervalResult& rhs) {
    if (lhs.has_value() != rhs.has_value()) return false;
    return lhs.has_value() ? lhs.value() == rhs.value() : lhs.error() == rhs.error();
  }
  [[nodiscard]] friend bool operator!=(const IntervalResult& lhs, const IntervalResult& rhs) {
    return !(lhs == rhs);
  }

 private:
  std::variant<Interval, IntervalError> storage_;
};

inline Interval::Result Interval::make(float lo, float hi) {
  if (hi < lo) return IntervalError::InvertedBounds;
  if (std::isnan(lo) || std::isnan(hi)) return IntervalError::NanBound;
  // Vanilla caches [0, 1], which canonicalizes a negative zero lower bound.
  return Interval{lo == 0.0f && hi == 1.0f ? 0.0f : lo, hi};
}

inline Interval::Result Interval::symmetric(float value) { return make(-value, value); }
inline Interval::Result Interval::exact(float value) { return make(value, value); }

template <typename F>
inline Interval::Result Interval::map_monotonic(F transform) const {
  if (is_nai()) return *this;
  const float a = transform(lo_);
  const float b = transform(hi_);
  if (std::isnan(a) || std::isnan(b)) return IntervalError::NanMappedBound;
  return make(density_interval_detail::java_min(a, b), density_interval_detail::java_max(a, b));
}

template <typename F>
inline Interval Interval::even_bounds(F transform) const {
  if (is_nai()) return *this;
  const float a = transform(lo_);
  const float b = transform(hi_);
  return checked_bounds(contains(0.0f) ? 0.0f : density_interval_detail::java_min(a, b),
                        density_interval_detail::java_max(a, b));
}

inline float Interval::min() const noexcept { return lo_; }
inline float Interval::max() const noexcept { return hi_; }
inline bool Interval::is_nai() const noexcept { return std::isnan(lo_); }
inline bool Interval::contains(float value) const noexcept { return value >= lo_ && value <= hi_; }
inline bool Interval::intersects(Interval other) const noexcept {
  return lo_ <= other.hi_ && hi_ >= other.lo_;
}

inline bool Interval::operator==(const Interval& other) const noexcept {
  if (is_nai() || other.is_nai()) return is_nai() && other.is_nai();
  return lo_ == other.lo_ && hi_ == other.hi_;
}

inline std::int32_t Interval::java_hash_code() const noexcept {
  const auto bits = [](float value) -> std::uint32_t {
    return std::isnan(value) ? 0x7fc00000u : std::bit_cast<std::uint32_t>(value);
  };
  return std::bit_cast<std::int32_t>(bits(lo_) * 31u + bits(hi_));
}

inline Interval Interval::encapsulating_values(float a, float b) {
  const bool a_nan = std::isnan(a);
  const bool b_nan = std::isnan(b);
  if (a_nan && b_nan) return NAI;
  if (a_nan) return exact(b).value();
  if (b_nan) return exact(a).value();
  return checked_bounds(density_interval_detail::java_min(a, b), density_interval_detail::java_max(a, b));
}

inline Interval::Result Interval::encapsulating(std::span<const Interval> intervals) {
  if (intervals.empty()) return IntervalError::EmptyInput;
  float lo = density_interval_detail::kInfinity;
  float hi = -density_interval_detail::kInfinity;
  for (const Interval& interval : intervals) {
    if (!interval.is_nai()) {
      lo = density_interval_detail::java_min(interval.lo_, lo);
      hi = density_interval_detail::java_max(interval.hi_, hi);
    }
  }
  if (hi < lo) return NAI;
  return make(lo, hi);
}

inline Interval::Result Interval::encapsulating(std::initializer_list<Interval> intervals) {
  return encapsulating(std::span<const Interval>(intervals.begin(), intervals.size()));
}

inline Interval Interval::checked_bounds(float lo, float hi) {
  Result result = make(lo, hi);
  if (!result) throw std::logic_error("ordered interval arithmetic");
  return result.value();
}

inline Interval Interval::arithmetic_bounds(float lo, float hi) {
  if (std::isnan(lo) || std::isnan(hi)) return NAI;
  return checked_bounds(lo, hi);
}

inline Interval Interval::add_range(Interval right) const {
  return arithmetic_bounds(lo_ + right.lo_, hi_ + right.hi_);
}

inline Interval Interval::subtract_range(Interval right) const {
  return arithmetic_bounds(lo_ - right.hi_, hi_ - right.lo_);
}

inline Interval Interval::multiply_range(Interval right) const {
  if (is_nai() || right.is_nai()) return NAI;
  const float a = density_interval_detail::mul_bound(lo_, right.lo_);
  const float b = density_interval_detail::mul_bound(lo_, right.hi_);
  const float c = density_interval_detail::mul_bound(hi_, right.lo_);
  const float d = density_interval_detail::mul_bound(hi_, right.hi_);
  using density_interval_detail::java_max;
  using density_interval_detail::java_min;
  return checked_bounds(java_min(java_min(a, b), java_min(c, d)),
                        java_max(java_max(a, b), java_max(c, d)));
}

inline Interval Interval::reciprocal() const {
  if (is_nai() || (lo_ == 0.0f && hi_ == 0.0f)) return NAI;
  if (!contains(0.0f)) return checked_bounds(1.0f / hi_, 1.0f / lo_);
  if (hi_ == 0.0f) return checked_bounds(-density_interval_detail::kInfinity, 1.0f / lo_);
  if (lo_ == 0.0f) return checked_bounds(1.0f / hi_, density_interval_detail::kInfinity);
  return INFINITE;
}

inline Interval Interval::divide_range(Interval right) const { return multiply_range(right.reciprocal()); }

inline Interval Interval::minimum(Interval right) const {
  return arithmetic_bounds(density_interval_detail::java_min(lo_, right.lo_),
                           density_interval_detail::java_min(hi_, right.hi_));
}

inline Interval Interval::maximum(Interval right) const {
  return arithmetic_bounds(density_interval_detail::java_max(lo_, right.lo_),
                           density_interval_detail::java_max(hi_, right.hi_));
}

inline Interval::Result Interval::clamp(float lo, float hi) const {
  if (lo > hi) return IntervalError::InvertedBounds;
  if (is_nai()) return NAI;
  if (lo_ >= hi) return exact(hi);
  if (hi_ <= lo) return exact(lo);
  return make(density_interval_detail::java_max(lo_, lo), density_interval_detail::java_min(hi_, hi));
}

inline Interval Interval::abs() const {
  return even_bounds([](float value) { return jmath::abs(value); });
}

inline Interval Interval::square() const {
  return even_bounds([](float value) { return value * value; });
}

inline Interval::Result Interval::log() const {
  if (is_nai() || hi_ < 0.0f) return NAI;
  const Interval clamped = maximum(exact(0.0f).value());
  // As in vanilla, only the endpoints are transformed; monotonicity is assumed.
  return clamped.map_monotonic([](float value) {
    return static_cast<float>(jmath::log(static_cast<double>(value)));
  });
}

inline Interval Interval::including_value(float value) const {
  if (std::isnan(value)) return *this;
  if (is_nai()) return exact(value).value();
  return checked_bounds(density_interval_detail::java_min(lo_, value),
                        density_interval_detail::java_max(hi_, value));
}

inline Interval Interval::power_base(float base, Interval exponent) {
  if (std::isnan(base) || exponent.is_nai()) return NAI;
  if (exponent.lo_ == exponent.hi_) {
    return encapsulating_values(density_interval_detail::java_power_f32(base, exponent.lo_),
                                density_interval_detail::java_power_f32(base, exponent.lo_));
  }
  if (base == 0.0f) {
    Interval range = exact(0.0f).value();
    if (exponent.contains(0.0f)) {
      if (exponent.hi_ == 0.0f) {
        range = checked_bounds(1.0f, density_interval_detail::kInfinity);
      } else if (exponent.lo_ == 0.0f) {
        range = checked_bounds(0.0f, 1.0f);
      } else {
        range = checked_bounds(0.0f, density_interval_detail::kInfinity);
      }
    } else if (exponent.hi_ < 0.0f) {
      range = exact(density_interval_detail::kInfinity).value();
    }
    return range.multiply_range(exact(std::copysign(1.0f, base)).value());
  }
  if (base == 1.0f) return exact(1.0f).value();
  if (base > 0.0f) {
    if (std::isfinite(exponent.lo_) && std::isfinite(exponent.hi_)) {
      return encapsulating_values(density_interval_detail::java_power_f32(base, exponent.lo_),
                                  density_interval_detail::java_power_f32(base, exponent.hi_));
    }
    if (std::isinf(exponent.lo_) && std::isinf(exponent.hi_)) {
      return checked_bounds(0.0f, density_interval_detail::kInfinity);
    }
    float lo = 0.0f;
    float hi = density_interval_detail::kInfinity;
    if (std::isinf(exponent.lo_)) {
      if (base < 1.0f) {
        lo = density_interval_detail::java_power_f32(base, exponent.hi_);
        hi = density_interval_detail::kInfinity;
      } else {
        hi = density_interval_detail::java_power_f32(base, exponent.hi_);
      }
    } else if (base < 1.0f) {
      hi = density_interval_detail::java_power_f32(base, exponent.lo_);
    } else {
      lo = density_interval_detail::java_power_f32(base, exponent.lo_);
    }
    return checked_bounds(lo, hi);
  }
  const float first = static_cast<float>(std::ceil(static_cast<double>(exponent.lo_)));
  const float last = static_cast<float>(std::floor(static_cast<double>(exponent.hi_)));
  if (last < first) return NAI;
  const float a = density_interval_detail::java_power_f32(base, first);
  const float b = density_interval_detail::java_power_f32(base, last);
  Interval result = encapsulating_values(a, b);
  if (std::isinf(first)) {
    result = result.including_value(-a);
  } else if (first + 1.0f < last) {
    result = result.including_value(density_interval_detail::java_power_f32(base, first + 1.0f));
  }
  if (std::isinf(last)) {
    result = result.including_value(-b);
  } else if (last - 1.0f > first) {
    result = result.including_value(density_interval_detail::java_power_f32(base, last - 1.0f));
  }
  return result;
}

inline Interval Interval::power(Interval exponent) const {
  if (is_nai() || exponent.is_nai()) return NAI;
  if (lo_ == hi_) return power_base(lo_, exponent);
  Interval result = encapsulating(std::initializer_list<Interval>{
                         power_base(lo_, exponent), power_base(hi_, exponent)})
                        .value();
  if (contains(0.0f)) {
    if (hi_ > 0.0f) {
      result = encapsulating(std::initializer_list<Interval>{result, power_base(0.0f, exponent)}).value();
    }
    if (lo_ < 0.0f) {
      result = encapsulating(std::initializer_list<Interval>{result, power_base(-0.0f, exponent)}).value();
    }
  }
  return result;
}

inline Interval Interval::lerp_ranges(Interval first, Interval second) const {
  if (is_nai() || first.is_nai() || second.is_nai()) return NAI;
  return encapsulating(std::initializer_list<Interval>{lerp_values(first.lo_, second.lo_),
                                                       lerp_values(first.hi_, second.lo_),
                                                       lerp_values(first.lo_, second.hi_),
                                                       lerp_values(first.hi_, second.hi_)})
      .value();
}

inline Interval Interval::lerp_values(float first, float second) const {
  if (is_nai() || std::isnan(first) || std::isnan(second)) return NAI;
  if (std::isfinite(first) && std::isfinite(second)) {
    return encapsulating_values(first + density_interval_detail::mul_bound(lo_, second - first),
                                first + density_interval_detail::mul_bound(hi_, second - first));
  }
  if (first == second) return exact(first).value();
  const float a = density_interval_detail::lerp_infinite_bound(lo_, first, second);
  const float b = density_interval_detail::lerp_infinite_bound(hi_, first, second);
  if (std::isnan(a) || std::isnan(b)) return NAI;
  return encapsulating_values(a, b);
}

inline Interval Interval::sign() const {
  if (is_nai()) return *this;
  if (lo_ == hi_) return exact(lo_ == 0.0f ? lo_ : std::copysign(1.0f, lo_)).value();
  if (contains(0.0f)) {
    return checked_bounds(lo_ == 0.0f ? 0.0f : -1.0f, hi_ == 0.0f ? 0.0f : 1.0f);
  }
  return exact(lo_ > 0.0f ? 1.0f : -1.0f).value();
}

} // namespace facile::core
