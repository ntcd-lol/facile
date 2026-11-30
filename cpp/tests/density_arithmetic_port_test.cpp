#include "facile/core/density_arithmetic.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>

namespace dc = facile::core;

namespace {

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

}  // namespace

int main() {
  const float nan_payload = std::bit_cast<float>(0x7fc01234u);

  // Java's zero exponent wins over every base, including NaN; NaN/infinite
  // exponent combinations are NaN.
  if (dc::java_power(2.0, 10.0) != 1024.0 || dc::java_power(-2.0, 3.0) != -8.0 ||
      dc::java_power(std::numeric_limits<double>::quiet_NaN(), 0.0) != 1.0 ||
      !std::isnan(dc::java_power(1.0, std::numeric_limits<double>::infinity())) ||
      !std::isnan(dc::java_power(2.0, std::numeric_limits<double>::quiet_NaN()))) {
    std::cerr << "java_power\n";
    return 1;
  }

  // Math.min/max collapse signed zeros differently; NaN operands yield the
  // canonical Rust f32::NAN bit pattern.
  if (bits(dc::java_min(0.0f, -0.0f)) != 0x80000000u ||
      bits(dc::java_max(-0.0f, 0.0f)) != 0x00000000u ||
      bits(dc::java_max(-0.0f, -0.0f)) != 0x80000000u ||
      bits(dc::java_min(0.0f, std::numeric_limits<float>::quiet_NaN())) != 0x7fc00000u) {
    std::cerr << "java_min/java_max\n";
    return 1;
  }

  {
    const auto op = dc::UnaryOp::clamp(-1.0f, 1.0f);
    if (op.apply(2.0f) != 1.0f || op.apply(-2.0f) != -1.0f || !std::isnan(op.apply(nan_payload))) {
      std::cerr << "clamp\n";
      return 1;
    }
  }

  if (dc::UnaryOp::abs().apply(-3.5f) != 3.5f || dc::UnaryOp::negate().apply(3.5f) != -3.5f ||
      dc::UnaryOp::square().apply(3.0f) != 9.0f || dc::UnaryOp::cube().apply(3.0f) != 27.0f ||
      dc::UnaryOp::sqrt().apply(9.0f) != 3.0f || dc::UnaryOp::log().apply(1.0f) != 0.0f ||
      dc::UnaryOp::reciprocal().apply(4.0f) != 0.25f ||
      bits(dc::UnaryOp::sign().apply(-0.0f)) != 0x80000000u ||
      dc::UnaryOp::sign().apply(-7.0f) != -1.0f || dc::UnaryOp::squeeze().apply(0.0f) != 0.0f) {
    std::cerr << "simple unary operations\n";
    return 1;
  }

  if (dc::UnaryOp::power_base(2.0).apply(3.0f) != 8.0f ||
      dc::UnaryOp::power_exponent(2.0).apply(3.0f) != 9.0f ||
      dc::UnaryOp::add(2.5f).apply(1.5f) != 4.0f ||
      dc::UnaryOp::subtract_from(10.0f).apply(3.0f) != 7.0f ||
      dc::UnaryOp::multiply(3.0f).apply(4.0f) != 12.0f ||
      dc::UnaryOp::divide_into(12.0f).apply(4.0f) != 3.0f ||
      dc::UnaryOp::leaky_relu(0.1f).apply(-2.0f) != -0.2f) {
    std::cerr << "constant unary operations\n";
    return 1;
  }

  {
    const auto op = dc::UnaryOp::constant_range_choice(-1.0f, 1.0f, 10.0f, -10.0f);
    if (op.apply(-1.0f) != 10.0f || op.apply(0.5f) != 10.0f || op.apply(1.0f) != -10.0f ||
        op.apply(nan_payload) != -10.0f) {
      std::cerr << "constant range choice\n";
      return 1;
    }
  }

  {
    const auto maximum = dc::UnaryOp::maximum(0.0f);
    const auto minimum = dc::UnaryOp::minimum(2.0f);
    if (bits(maximum.apply(-0.0f)) != 0x00000000u || bits(maximum.apply(-0.0f, true)) != 0x80000000u ||
        bits(minimum.apply(nan_payload)) != 0x7fc00000u ||
        bits(minimum.apply(nan_payload, true)) != 0x7fc01234u) {
      std::cerr << "scalar vs bulk min/max\n";
      return 1;
    }
  }

  {
    std::array<float, 3> buffer{-2.0f, 0.5f, 4.0f};
    dc::UnaryOp::clamp(-1.0f, 1.0f).apply_bulk(buffer);
    if (buffer != std::array<float, 3>{-1.0f, 0.5f, 1.0f}) {
      std::cerr << "unary bulk clamp\n";
      return 1;
    }
    // Bulk minimum is `right < value ? right : value`: 0.25 lowers 0.5 and 1.0,
    // while -1.0 is already smaller and is kept.
    dc::UnaryOp::minimum(0.25f).apply_bulk(buffer);
    if (buffer != std::array<float, 3>{-1.0f, 0.25f, 0.25f}) {
      std::cerr << "unary bulk minimum\n";
      return 1;
    }
    dc::UnaryOp::maximum(2.0f).apply_bulk(buffer);
    if (buffer != std::array<float, 3>{2.0f, 2.0f, 2.0f}) {
      std::cerr << "unary bulk maximum\n";
      return 1;
    }
  }

  if (dc::BinaryOp::add().apply(2.0f, 3.0f) != 5.0f ||
      dc::BinaryOp::subtract().apply(2.0f, 3.0f) != -1.0f ||
      dc::BinaryOp::multiply().apply(2.0f, 3.0f) != 6.0f ||
      dc::BinaryOp::divide().apply(6.0f, 3.0f) != 2.0f ||
      dc::BinaryOp::minimum(5.0f).apply(3.0f, 7.0f) != 3.0f ||
      dc::BinaryOp::maximum(2.0f).apply(4.0f, 3.0f) != 4.0f ||
      bits(dc::BinaryOp::maximum(0.0f).apply(-0.0f, 0.0f)) != 0x00000000u ||
      bits(dc::BinaryOp::maximum(0.0f).apply(-0.0f, 0.0f, true)) != 0x80000000u) {
    std::cerr << "binary operations\n";
    return 1;
  }

  {
    const auto short_circuit = dc::binary_sample_short_circuit(dc::BinaryOp::divide(), 0.0f);
    if (!short_circuit || bits(*short_circuit) != 0x00000000u) {
      std::cerr << "binary divide short circuit\n";
      return 1;
    }
    const auto skip_min = dc::binary_sample_short_circuit(dc::BinaryOp::minimum(5.0f), 3.0f);
    const auto skip_max = dc::binary_sample_short_circuit(dc::BinaryOp::maximum(2.0f), 4.0f);
    if (!skip_min || *skip_min != 3.0f || !skip_max || *skip_max != 4.0f ||
        dc::binary_sample_short_circuit(dc::BinaryOp::add(), 0.0f).has_value()) {
      std::cerr << "binary bound short circuits\n";
      return 1;
    }
    std::array<float, 3> buffer{6.0f, 3.0f, -4.0f};
    const std::array<float, 3> right{2.0f, 0.0f, 4.0f};
    dc::BinaryOp::add().apply_bulk(buffer, right);
    if (buffer != std::array<float, 3>{8.0f, 3.0f, 0.0f}) {
      std::cerr << "binary bulk add\n";
      return 1;
    }
    dc::BinaryOp::divide().apply_bulk(buffer, right);
    if (buffer[0] != 4.0f || !std::isinf(buffer[1]) || buffer[1] < 0.0f ||
        bits(buffer[2]) != 0x00000000u) {
      std::cerr << "binary bulk divide\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
