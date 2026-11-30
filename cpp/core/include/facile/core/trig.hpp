#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace facile::core::trig {

// Vanilla quantized float sine table, ported from horizon-core geometry::trig.
inline constexpr float kDegToRad = 0.01745329238474369f;  // f32::from_bits(0x3c8efa35)
inline constexpr float kRadToDeg = 57.29577951308232f;     // f32::from_bits(0x42652ee0)
inline constexpr double kScale = 10430.378350470453;

[[nodiscard]] inline const std::array<float, 65536>& sine_table() {
  static const std::array<float, 65536> table = [] {
    std::array<float, 65536> t{};
    for (int i = 0; i < 65536; ++i) t[i] = static_cast<float>(std::sin(static_cast<double>(i) / kScale));
    return t;
  }();
  return table;
}

[[nodiscard]] inline float sin(double angle) { return sine_table()[static_cast<std::uint64_t>(static_cast<std::int64_t>(angle * kScale) & 65535)]; }
[[nodiscard]] inline float cos(double angle) { return sine_table()[static_cast<std::uint64_t>((static_cast<std::int64_t>(angle * kScale + 16384.0)) & 65535)]; }

} // namespace facile::core::trig
