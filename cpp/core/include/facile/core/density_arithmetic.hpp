#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

#include "facile/core/jmath.hpp"

namespace facile::core {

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
    // Java Math.min merges the signs of two zeros; the OR keeps -0.0 if either operand has it.
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b));
  }
  return a <= b ? a : b;
}

[[nodiscard]] inline float java_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    // Java Math.max merges the signs of two zeros; the AND keeps +0.0 unless both are negative.
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b));
  }
  return a >= b ? a : b;
}

namespace detail {

[[nodiscard]] inline float density_clamp(float value, float lo, float hi) {
  if (value < lo) return lo;
  return java_min(value, hi);
}

}  // namespace detail

// Compiled unary density operation with its constant operands, ported from
// horizon-core's density::arithmetic::UnaryOp. Graph compilation is separate.
struct UnaryOp {
  enum class Kind {
    Abs,
    Negate,
    Square,
    Cube,
    Sqrt,
    Log,
    PowerBase,
    PowerExponent,
    Reciprocal,
    Sign,
    Squeeze,
    LeakyRelu,
    Add,
    SubtractFrom,
    Multiply,
    DivideInto,
    Minimum,
    Maximum,
    ConstantRangeChoice,
    Clamp,
  };
  struct ConstantRangeChoice {
    float min_inclusive;
    float max_exclusive;
    float inside;
    float outside;
  };
  struct ClampRange {
    float min;
    float max;
  };

  Kind kind = Kind::Abs;
  double power = 0.0;  // PowerBase / PowerExponent
  float operand = 0.0f;  // the other unary operations with a constant
  ConstantRangeChoice range{};
  ClampRange clamp_range{};

  static UnaryOp make(Kind kind) {
    UnaryOp op;
    op.kind = kind;
    return op;
  }
  static UnaryOp abs() { return make(Kind::Abs); }
  static UnaryOp negate() { return make(Kind::Negate); }
  static UnaryOp square() { return make(Kind::Square); }
  static UnaryOp cube() { return make(Kind::Cube); }
  static UnaryOp sqrt() { return make(Kind::Sqrt); }
  static UnaryOp log() { return make(Kind::Log); }
  static UnaryOp power_base(double base) {
    UnaryOp op = make(Kind::PowerBase);
    op.power = base;
    return op;
  }
  static UnaryOp power_exponent(double exponent) {
    UnaryOp op = make(Kind::PowerExponent);
    op.power = exponent;
    return op;
  }
  static UnaryOp reciprocal() { return make(Kind::Reciprocal); }
  static UnaryOp sign() { return make(Kind::Sign); }
  static UnaryOp squeeze() { return make(Kind::Squeeze); }
  static UnaryOp leaky_relu(float factor) {
    UnaryOp op = make(Kind::LeakyRelu);
    op.operand = factor;
    return op;
  }
  static UnaryOp add(float right) {
    UnaryOp op = make(Kind::Add);
    op.operand = right;
    return op;
  }
  static UnaryOp subtract_from(float left) {
    UnaryOp op = make(Kind::SubtractFrom);
    op.operand = left;
    return op;
  }
  static UnaryOp multiply(float right) {
    UnaryOp op = make(Kind::Multiply);
    op.operand = right;
    return op;
  }
  static UnaryOp divide_into(float left) {
    UnaryOp op = make(Kind::DivideInto);
    op.operand = left;
    return op;
  }
  static UnaryOp minimum(float right) {
    UnaryOp op = make(Kind::Minimum);
    op.operand = right;
    return op;
  }
  static UnaryOp maximum(float right) {
    UnaryOp op = make(Kind::Maximum);
    op.operand = right;
    return op;
  }
  static UnaryOp constant_range_choice(float min_inclusive, float max_exclusive, float inside,
                                        float outside) {
    UnaryOp op = make(Kind::ConstantRangeChoice);
    op.range = {min_inclusive, max_exclusive, inside, outside};
    return op;
  }
  static UnaryOp clamp(float lo, float hi) {
    UnaryOp op = make(Kind::Clamp);
    op.clamp_range = {lo, hi};
    return op;
  }

  // `bulk` is the vanilla volume path: min/max use plain comparisons and skip
  // Java's NaN canonicalization and signed-zero merging.
  [[nodiscard]] float apply(float value, bool bulk = false) const {
    switch (kind) {
      case Kind::Abs:
        return std::abs(value);
      case Kind::Negate:
        return -value;
      case Kind::Square:
        return value * value;
      case Kind::Cube:
        return value * value * value;
      case Kind::Sqrt:
        return static_cast<float>(jmath::sqrt(static_cast<double>(value)));
      case Kind::Log:
        return static_cast<float>(jmath::log(static_cast<double>(value)));
      case Kind::PowerBase:
        return static_cast<float>(java_power(power, static_cast<double>(value)));
      case Kind::PowerExponent:
        return static_cast<float>(java_power(static_cast<double>(value), power));
      case Kind::Reciprocal:
        return 1.0f / value;
      case Kind::Sign:
        if (value == 0.0f || std::isnan(value)) return value;
        return std::copysign(1.0f, value);
      case Kind::Squeeze: {
        const float v = detail::density_clamp(value, -1.0f, 1.0f);
        return v / 2.0f - v * v * v / 24.0f;
      }
      case Kind::LeakyRelu:
        return value > 0.0f ? value : value * operand;
      case Kind::Add:
        return value + operand;
      case Kind::SubtractFrom:
        return operand - value;
      case Kind::Multiply:
        return value * operand;
      case Kind::DivideInto:
        return operand / value;
      case Kind::Minimum:
        return bulk ? (operand < value ? operand : value) : java_min(value, operand);
      case Kind::Maximum:
        return bulk ? (operand > value ? operand : value) : java_max(value, operand);
      case Kind::Clamp:
        return detail::density_clamp(value, clamp_range.min, clamp_range.max);
      case Kind::ConstantRangeChoice:
        return (value >= range.min_inclusive && value < range.max_exclusive) ? range.inside
                                                                            : range.outside;
    }
    return value;
  }

  // Rust dispatches once per volume into fixed-operation loops; their shared
  // expression is this scalar apply with bulk=true, so the result is the same.
  void apply_bulk(std::span<float> buffer) const {
    for (float& value : buffer) value = apply(value, true);
  }
};

// A compiled binary density operation. The bounds are baked into vanilla's
// min/max samplers; computing them from a graph is a separate compiler step.
struct BinaryOp {
  enum class Kind { Add, Subtract, Multiply, Divide, Minimum, Maximum };

  Kind kind = Kind::Add;
  float bound = 0.0f;  // right_min for Minimum, right_max for Maximum

  static BinaryOp make(Kind kind) {
    BinaryOp op;
    op.kind = kind;
    return op;
  }
  static BinaryOp add() { return make(Kind::Add); }
  static BinaryOp subtract() { return make(Kind::Subtract); }
  static BinaryOp multiply() { return make(Kind::Multiply); }
  static BinaryOp divide() { return make(Kind::Divide); }
  static BinaryOp minimum(float right_min) {
    BinaryOp op = make(Kind::Minimum);
    op.bound = right_min;
    return op;
  }
  static BinaryOp maximum(float right_max) {
    BinaryOp op = make(Kind::Maximum);
    op.bound = right_max;
    return op;
  }

  // `bulk` has the same meaning as for UnaryOp: no Java NaN/signed-zero rules.
  [[nodiscard]] float apply(float left, float right, bool bulk = false) const {
    switch (kind) {
      case Kind::Add:
        return left + right;
      case Kind::Subtract:
        return left - right;
      case Kind::Multiply:
        return left * right;
      case Kind::Divide:
        return left / right;
      case Kind::Minimum:
        return bulk ? (right < left ? right : left) : java_min(left, right);
      case Kind::Maximum:
        return bulk ? (right > left ? right : left) : java_max(left, right);
    }
    return left;
  }

  // As in Rust's zip, the shorter span limits the number of written elements.
  void apply_bulk(std::span<float> buffer, std::span<const float> right) const {
    const std::size_t count = buffer.size() < right.size() ? buffer.size() : right.size();
    for (std::size_t i = 0; i < count; ++i) buffer[i] = apply(buffer[i], right[i], true);
  }
};

// BinarySampler avoids sampling its right input in these cases; the returned
// value is the sampler's result without consulting that input.
[[nodiscard]] inline std::optional<float> binary_sample_short_circuit(const BinaryOp& op,
                                                                      float left) {
  if ((op.kind == BinaryOp::Kind::Multiply || op.kind == BinaryOp::Kind::Divide) && left == 0.0f) {
    return 0.0f;
  }
  if (op.kind == BinaryOp::Kind::Minimum && left <= op.bound) return left;
  if (op.kind == BinaryOp::Kind::Maximum && left >= op.bound) return left;
  return std::nullopt;
}

}  // namespace facile::core
