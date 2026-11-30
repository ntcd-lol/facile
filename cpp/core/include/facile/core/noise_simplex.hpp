#pragma once

// Port of horizon-core/src/noise/simplex.rs (2D/3D simplex sampler and the
// gradient table it shares with Perlin). Coordinates and corner arithmetic are
// double; only the public get2/get3 results are cast to float.

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "facile/core/random.hpp"

namespace facile::core {

class SimplexNoise;

template <class R>
concept SimplexRandomSource = requires(R& random) {
  { random.next_double() } -> std::convertible_to<double>;
  { random.next_int_bound(std::int32_t{1}) } -> std::convertible_to<std::int32_t>;
};

namespace simplex_detail {

// Same table as horizon-core/src/noise/mod.rs; simplex uses the first 12 entries.
inline constexpr std::array<std::array<std::int32_t, 3>, 16> kGradients{{
    {1, 1, 0},    {-1, 1, 0},   {1, -1, 0},  {-1, -1, 0},
    {1, 0, 1},    {-1, 0, 1},   {1, 0, -1},  {-1, 0, -1},
    {0, 1, 1},    {0, -1, 1},   {0, 1, -1},  {0, -1, -1},
    {1, 1, 0},    {0, -1, 1},   {-1, 1, 0},  {0, -1, -1},
}};

// Rust's `f64 as i32` saturates and maps NaN to zero; a plain C++ cast of an
// out-of-range double is undefined behaviour.
[[nodiscard]] inline std::int32_t floor_i32(double value) noexcept {
  if (std::isnan(value)) return 0;
  if (value >= 2147483647.0) return std::numeric_limits<std::int32_t>::max();
  if (value <= -2147483648.0) return std::numeric_limits<std::int32_t>::min();
  const auto truncated = static_cast<std::int32_t>(value);
  if (value < static_cast<double>(truncated)) {
    return truncated == std::numeric_limits<std::int32_t>::min() ? truncated : truncated - 1;
  }
  return truncated;
}

[[nodiscard]] inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] inline std::int32_t mask_byte(std::int32_t value) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(value) & 255u);
}

} // namespace simplex_detail

// Immutable offsets and permutation table. Mirrors GradientTable::new: the
// three offset draws happen even when scale is zero, then 256 Fisher-Yates swaps.
class GradientTable {
public:
  template <SimplexRandomSource R>
  explicit GradientTable(R& random, double offset_scale) {
    for (double& offset : offsets_) {
      offset = static_cast<double>(random.next_double()) * offset_scale;
    }
    // Rust's `from_fn(|i| i as u8)`: the swaps start from the identity table.
    for (std::size_t i = 0; i < permutations_.size(); ++i) {
      permutations_[i] = static_cast<std::uint8_t>(i);
    }
    for (std::size_t i = 0; i < permutations_.size(); ++i) {
      const auto bound = static_cast<std::int32_t>(permutations_.size() - i);
      const auto draw = static_cast<std::int32_t>(random.next_int_bound(bound));
      const auto other = i + static_cast<std::size_t>(draw);
      std::swap(permutations_[i], permutations_[other]);
    }
  }

  [[nodiscard]] const std::array<double, 3>& offsets() const noexcept { return offsets_; }
  [[nodiscard]] const std::array<std::uint8_t, 256>& permutations() const noexcept { return permutations_; }

private:
  friend class SimplexNoise;

  [[nodiscard]] std::int32_t permute(std::int32_t index) const noexcept {
    return static_cast<std::int32_t>(permutations_[static_cast<std::size_t>(simplex_detail::mask_byte(index))]);
  }

  std::array<double, 3> offsets_{};
  std::array<std::uint8_t, 256> permutations_{};
};

class SimplexNoise {
public:
  // Rust's `new` uses offset scale 256; `with_skipped_offsets(false)` does too.
  template <SimplexRandomSource R>
  explicit SimplexNoise(R& random) : table_(random, 256.0) {}

  template <SimplexRandomSource R>
  SimplexNoise(R& random, bool skip_offsets) : table_(random, skip_offsets ? 0.0 : 256.0) {}

  template <SimplexRandomSource R>
  [[nodiscard]] static SimplexNoise from_random(R& random) {
    return SimplexNoise(random);
  }

  template <SimplexRandomSource R>
  [[nodiscard]] static SimplexNoise with_skipped_offsets(R& random, bool skip_offsets) {
    return SimplexNoise(random, skip_offsets);
  }

  [[nodiscard]] const GradientTable& table() const noexcept { return table_; }
  [[nodiscard]] static constexpr std::array<float, 2> range() noexcept { return {-2.0f, 2.0f}; }

  [[nodiscard]] float get2(double x, double y) const noexcept {
    return static_cast<float>(get2_f64(x, y));
  }

  [[nodiscard]] double get2_f64(double x, double y) const noexcept;

  [[nodiscard]] float get3(double x, double y, double z) const noexcept {
    return static_cast<float>(get3_f64(x, y, z));
  }

  [[nodiscard]] double get3_f64(double x, double y, double z) const noexcept;

private:
  // A negative attenuation contributes zero; NaN takes the arithmetic path.
  [[nodiscard]] static double corner(std::size_t gradient, const std::array<double, 3>& point,
                                     double radius) noexcept {
    const double attenuation =
        radius - point[0] * point[0] - point[1] * point[1] - point[2] * point[2];
    if (attenuation < 0.0) return 0.0;
    const double squared = attenuation * attenuation;
    const auto& g = simplex_detail::kGradients[gradient];
    return squared * squared * (static_cast<double>(g[0]) * point[0] +
                                static_cast<double>(g[1]) * point[1] +
                                static_cast<double>(g[2]) * point[2]);
  }

  GradientTable table_;
};

inline double SimplexNoise::get2_f64(double x, double y) const noexcept {
  const auto& offsets = table_.offsets();
  x = x + offsets[0];
  y = y + offsets[1];
  const double root3 = std::sqrt(3.0);
  const double skew = 0.5 * (root3 - 1.0);
  const double unskew = (3.0 - root3) / 6.0;
  const double skew_shift = (x + y) * skew;
  const std::int32_t i = simplex_detail::floor_i32(x + skew_shift);
  const std::int32_t j = simplex_detail::floor_i32(y + skew_shift);
  // Rust wraps i32 addition before converting back to f64.
  const double cell_shift =
      static_cast<double>(simplex_detail::wrapping_add_i32(i, j)) * unskew;
  const double dx = x - (static_cast<double>(i) - cell_shift);
  const double dy = y - (static_cast<double>(j) - cell_shift);
  std::int32_t a = 0;
  std::int32_t b = 1;
  if (dx > dy) {
    a = 1;
    b = 0;
  }
  const std::int32_t im = simplex_detail::mask_byte(i);
  const std::int32_t jm = simplex_detail::mask_byte(j);
  // Simplex selects a gradient by remainder 12, not by masking with 15.
  const auto grad = [this, im, jm](std::int32_t da, std::int32_t db) -> std::size_t {
    return static_cast<std::size_t>(table_.permute(im + da + table_.permute(jm + db)) % 12);
  };
  const double first = corner(grad(0, 0), {dx, dy, 0.0}, 0.5);
  const double second = corner(grad(a, b),
                               {dx - static_cast<double>(a) + unskew,
                                dy - static_cast<double>(b) + unskew, 0.0},
                               0.5);
  const double third = corner(grad(1, 1),
                              {dx - 1.0 + 2.0 * unskew, dy - 1.0 + 2.0 * unskew, 0.0},
                              0.5);
  return 70.0 * (first + second + third);
}

inline double SimplexNoise::get3_f64(double x, double y, double z) const noexcept {
  const auto& offsets = table_.offsets();
  const std::array<double, 3> shifted{
      x + offsets[0], y + offsets[1], z + offsets[2],
  };
  const double skew = (shifted[0] + shifted[1] + shifted[2]) * (1.0 / 3.0);
  std::array<std::int32_t, 3> cell{};
  for (std::size_t k = 0; k < 3; ++k) {
    cell[k] = simplex_detail::floor_i32(shifted[k] + skew);
  }
  const std::int32_t cell_sum = simplex_detail::wrapping_add_i32(
      simplex_detail::wrapping_add_i32(cell[0], cell[1]), cell[2]);
  const double unskew = static_cast<double>(cell_sum) * (1.0 / 6.0);
  std::array<double, 3> point{};
  for (std::size_t k = 0; k < 3; ++k) {
    point[k] = shifted[k] - (static_cast<double>(cell[k]) - unskew);
  }
  const double px = point[0];
  const double py = point[1];
  const double pz = point[2];
  std::array<std::int32_t, 3> a{};
  std::array<std::int32_t, 3> b{};
  if (px >= py) {
    if (py >= pz) {
      a = {1, 0, 0};
      b = {1, 1, 0};
    } else if (px >= pz) {
      a = {1, 0, 0};
      b = {1, 0, 1};
    } else {
      a = {0, 0, 1};
      b = {1, 0, 1};
    }
  } else if (py < pz) {
    a = {0, 0, 1};
    b = {0, 1, 1};
  } else if (px < pz) {
    a = {0, 1, 0};
    b = {0, 1, 1};
  } else {
    a = {0, 1, 0};
    b = {1, 1, 0};
  }
  for (auto& value : cell) value = simplex_detail::mask_byte(value);
  const auto grad = [this, &cell](const std::array<std::int32_t, 3>& delta) -> std::size_t {
    // Three nested permutations, as in Rust: permute(x + permute(y + permute(z))).
    const std::int32_t index = table_.permute(
        cell[0] + delta[0] +
        table_.permute(cell[1] + delta[1] + table_.permute(cell[2] + delta[2])));
    return static_cast<std::size_t>(index % 12);
  };

  const auto with_offset = [&point](const std::array<std::int32_t, 3>& delta, double offset) {
    std::array<double, 3> out{};
    for (std::size_t k = 0; k < 3; ++k) {
      out[k] = point[k] - static_cast<double>(delta[k]) + offset;
    }
    return out;
  };
  const std::array<std::int32_t, 3> zero{};
  const std::array<std::int32_t, 3> ones{1, 1, 1};
  const double first = corner(grad(zero), point, 0.6);
  const double second = corner(grad(a), with_offset(a, 1.0 / 6.0), 0.6);
  const double third = corner(grad(b), with_offset(b, 1.0 / 3.0), 0.6);
  std::array<double, 3> last{};
  for (std::size_t k = 0; k < 3; ++k) {
    last[k] = point[k] - 1.0 + 0.5;
  }
  const double fourth = corner(grad(ones), last, 0.6);
  return 32.0 * (first + second + third + fourth);
}

} // namespace facile::core
