#pragma once

// Port of crates/horizon-core/src/noise/perlin.rs (plus the helpers it uses from
// noise/mod.rs and noise/volume.rs). Sampling coordinates are double; Perlin
// interpolation and derivatives are float, with Rust's operation order kept.

#include "facile/core/random.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core {

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

struct NanRange {};

// Rust Result<(), DensityError>: nullopt means Ok.
using PerlinDensityResult = std::optional<DensityError>;

namespace perlin_detail {

inline constexpr std::size_t kStackY = 64;
inline constexpr std::size_t kTabulateChanges = 4;

// Rust rounds every float operation to f32. A bit-cast round trip keeps the
// intermediate rounded even if the compiler would otherwise contract a*b+c.
[[nodiscard]] inline float round_f32(float value) noexcept {
  return std::bit_cast<float>(std::bit_cast<std::uint32_t>(value));
}
[[nodiscard]] inline float add(float a, float b) noexcept { return round_f32(a + b); }
[[nodiscard]] inline float sub(float a, float b) noexcept { return round_f32(a - b); }
[[nodiscard]] inline float mul(float a, float b) noexcept { return round_f32(a * b); }

[[nodiscard]] inline std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] inline std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

// Rust's `f64 as i32` saturates and maps NaN to zero; the C++ cast does not.
[[nodiscard]] inline std::int32_t floor_i32(double value) noexcept {
  constexpr std::int32_t kMin = std::numeric_limits<std::int32_t>::min();
  constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
  if (std::isnan(value)) return 0;
  if (value >= static_cast<double>(kMax)) return kMax;
  if (value <= static_cast<double>(kMin)) return kMin;
  const auto truncated = static_cast<std::int32_t>(value);
  if (value < static_cast<double>(truncated)) return truncated == kMin ? kMin : truncated - 1;
  return truncated;
}

inline constexpr std::array<std::array<float, 3>, 16> kPerlinGradients{{
    {1.0f, 1.0f, 0.0f},   {-1.0f, 1.0f, 0.0f},  {1.0f, -1.0f, 0.0f},  {-1.0f, -1.0f, 0.0f},
    {1.0f, 0.0f, 1.0f},   {-1.0f, 0.0f, 1.0f},  {1.0f, 0.0f, -1.0f},  {-1.0f, 0.0f, -1.0f},
    {0.0f, 1.0f, 1.0f},   {0.0f, -1.0f, 1.0f},  {0.0f, 1.0f, -1.0f},  {0.0f, -1.0f, -1.0f},
    {1.0f, 1.0f, 0.0f},   {0.0f, -1.0f, 1.0f},  {-1.0f, 1.0f, 0.0f},  {0.0f, -1.0f, -1.0f},
}};

[[nodiscard]] inline float dot(const std::array<float, 3>& gradient,
                               const std::array<float, 3>& point) noexcept {
  return add(add(mul(gradient[0], point[0]), mul(gradient[1], point[1])),
             mul(gradient[2], point[2]));
}

[[nodiscard]] inline float smoothstep(float value) noexcept {
  const auto inner = add(mul(value, sub(mul(value, 6.0f), 15.0f)), 10.0f);
  return mul(mul(mul(value, value), value), inner);
}

[[nodiscard]] inline float smoothstep_derivative(float value) noexcept {
  auto result = mul(30.0f, value);
  result = mul(result, value);
  result = mul(result, sub(value, 1.0f));
  return mul(result, sub(value, 1.0f));
}

[[nodiscard]] inline float lerp(float delta, float start, float end) noexcept {
  return add(start, mul(delta, sub(end, start)));
}

[[nodiscard]] inline float lerp2(float a, float b, std::array<float, 4> values) noexcept {
  return lerp(b, lerp(a, values[0], values[1]), lerp(a, values[2], values[3]));
}

[[nodiscard]] inline float lerp3(std::array<float, 3> fade, std::array<float, 8> values) noexcept {
  return lerp(fade[2],
              lerp2(fade[0], fade[1], {values[0], values[1], values[2], values[3]}),
              lerp2(fade[0], fade[1], {values[4], values[5], values[6], values[7]}));
}

[[nodiscard]] inline double compute_fudge_y(double input_y, double relative_y, double scale) noexcept {
  // The 1e-7 is the f32 constant promoted to f64, as in Rust.
  const double limited = (input_y >= 0.0 && input_y < relative_y) ? input_y : relative_y;
  return static_cast<double>(floor_i32(limited / scale + static_cast<double>(1e-7f))) * scale;
}

} // namespace perlin_detail

// Vanilla's periodic coordinate reduction with the Far Lands flag off.
[[nodiscard]] inline double wrap(double value) noexcept {
  const double half = std::bit_cast<double>(std::bit_cast<std::uint64_t>(16777216.0) - 1ULL);
  if (value >= -half && value < half) return value;
  return value - std::floor(value / 33554432.0 + 0.5) * 33554432.0;
}

// Bounded strided density volume. Flat layout is Z, X, Y (Y innermost).
class DensityVolume {
public:
  using Sizes = std::array<std::int32_t, 3>;
  using Coords = std::array<std::int32_t, 3>;
  using Result = std::variant<DensityVolume, DensityError>;

  // Rust's `new` returns Result; `new` is a keyword in C++.
  [[nodiscard]] static Result create(Sizes sizes, Coords minimum, Coords steps) noexcept {
    for (std::int32_t value : sizes) {
      if (value <= 0) return DensityError::NonpositiveDimensions;
    }
    for (std::int32_t value : steps) {
      if (value <= 0) return DensityError::NonpositiveSteps;
    }
    std::array<std::size_t, 3> extents{};
    std::size_t total = 1;
    constexpr std::size_t limit = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    for (std::size_t i = 0; i < extents.size(); ++i) {
      extents[i] = static_cast<std::size_t>(sizes[i]);
      if (total > limit / extents[i]) return DensityError::VolumeTooLarge;
      total *= extents[i];
    }
    return DensityVolume(extents, minimum, steps, total);
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const noexcept { return sizes_; }
  [[nodiscard]] Coords minimum() const noexcept { return minimum_; }
  [[nodiscard]] Coords steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const noexcept {
    // Rust casts the usize index to i32 before the wrapping multiply and add.
    const auto index_i32 = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(index));
    return perlin_detail::wrapping_add(minimum_[axis],
                                       perlin_detail::wrapping_mul(index_i32, steps_[axis]));
  }

private:
  DensityVolume(std::array<std::size_t, 3> sizes, Coords minimum, Coords steps,
                std::size_t size) noexcept
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  std::array<std::size_t, 3> sizes_{};
  Coords minimum_{};
  Coords steps_{};
  std::size_t size_ = 0;
};

// Immutable offsets and permutation table shared by gradient samplers.
class GradientTable {
public:
  template <class RandomSource>
  [[nodiscard]] static GradientTable create(RandomSource& random, double offset_scale) {
    GradientTable table;
    // Zero scale still consumes all three draws.
    for (double& offset : table.offsets_) offset = random.next_double() * offset_scale;
    for (std::size_t i = 0; i < table.permutations_.size(); ++i) {
      table.permutations_[i] = static_cast<std::uint8_t>(i);
    }
    for (std::size_t i = 0; i < table.permutations_.size(); ++i) {
      const auto other = i + static_cast<std::size_t>(
                                random.next_int_bound(static_cast<std::int32_t>(
                                    table.permutations_.size() - i)));
      std::swap(table.permutations_[i], table.permutations_[other]);
    }
    return table;
  }

  [[nodiscard]] const std::array<double, 3>& offsets() const noexcept { return offsets_; }
  [[nodiscard]] const std::array<std::uint8_t, 256>& permutations() const noexcept {
    return permutations_;
  }
  [[nodiscard]] std::int32_t permute(std::int32_t index) const noexcept {
    return static_cast<std::int32_t>(permutations_[static_cast<std::size_t>(index & 255)]);
  }

private:
  std::array<double, 3> offsets_{};
  std::array<std::uint8_t, 256> permutations_{};
};

class PerlinNoise {
public:
  template <class RandomSource>
  [[nodiscard]] static PerlinNoise create(RandomSource& random) {
    return PerlinNoise(GradientTable::create(random, 256.0));
  }

  explicit PerlinNoise(GradientTable table) : table_(std::move(table)) {}

  [[nodiscard]] const GradientTable& table() const noexcept { return table_; }
  [[nodiscard]] static constexpr std::array<float, 2> range() noexcept { return {-2.0f, 2.0f}; }

  [[nodiscard]] float get2(double x, double z) const noexcept {
    return get3(wrap(x), 0.0, wrap(z));
  }

  [[nodiscard]] float get3(double x, double y, double z) const noexcept {
    const auto coordinates = this->coordinates({x, y, z});
    const std::array<float, 3> point{static_cast<float>(coordinates.relative[0]),
                                     static_cast<float>(coordinates.relative[1]),
                                     static_cast<float>(coordinates.relative[2])};
    return sample(coordinates.cell, point, point[1]);
  }

  // Adds the sampled value into `derivative` (it is not overwritten).
  [[nodiscard]] float noise_with_derivative(double x, double y, double z,
                                            std::array<float, 3>& derivative) const noexcept {
    const auto coordinates = this->coordinates({x, y, z});
    const std::array<float, 3> point{static_cast<float>(coordinates.relative[0]),
                                     static_cast<float>(coordinates.relative[1]),
                                     static_cast<float>(coordinates.relative[2])};
    const auto gradients = this->gradients(coordinates.cell);
    const auto values = corner_values(gradients, point);
    const std::array<float, 3> fade{perlin_detail::smoothstep(point[0]),
                                    perlin_detail::smoothstep(point[1]),
                                    perlin_detail::smoothstep(point[2])};
    std::array<float, 3> gradient{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      gradient[axis] = perlin_detail::lerp3(
          fade, {gradients[0][axis], gradients[1][axis], gradients[2][axis], gradients[3][axis],
                 gradients[4][axis], gradients[5][axis], gradients[6][axis], gradients[7][axis]});
    }
    const std::array<float, 3> changes{
        perlin_detail::lerp2(fade[1], fade[2],
                             {perlin_detail::sub(values[1], values[0]),
                              perlin_detail::sub(values[3], values[2]),
                              perlin_detail::sub(values[5], values[4]),
                              perlin_detail::sub(values[7], values[6])}),
        perlin_detail::lerp2(fade[2], fade[0],
                             {perlin_detail::sub(values[2], values[0]),
                              perlin_detail::sub(values[6], values[4]),
                              perlin_detail::sub(values[3], values[1]),
                              perlin_detail::sub(values[7], values[5])}),
        perlin_detail::lerp2(fade[0], fade[1],
                             {perlin_detail::sub(values[4], values[0]),
                              perlin_detail::sub(values[5], values[1]),
                              perlin_detail::sub(values[6], values[2]),
                              perlin_detail::sub(values[7], values[3])}),
    };
    for (std::size_t axis = 0; axis < 3; ++axis) {
      derivative[axis] = perlin_detail::add(
          derivative[axis],
          perlin_detail::add(gradient[axis],
                             perlin_detail::mul(perlin_detail::smoothstep_derivative(point[axis]),
                                                changes[axis])));
    }
    return perlin_detail::lerp3(fade, values);
  }

  [[nodiscard]] PerlinDensityResult add_to_volume(std::span<float> buffer,
                                                  const DensityVolume& volume, double xz_scale,
                                                  double y_scale, float amplitude) const {
    return add_volume<true>(buffer, volume, xz_scale, y_scale, amplitude, std::nullopt, {});
  }

  // Bit `y` of `needed[column]` selects the Ys the caller reads; columns are
  // in buffer order. An invalid or too-short mask means every Y is added.
  [[nodiscard]] PerlinDensityResult add_to_needed(std::span<float> buffer,
                                                  const DensityVolume& volume, double xz_scale,
                                                  double y_scale, float amplitude,
                                                  std::span<const std::uint64_t> needed) const {
    return add_volume<true>(buffer, volume, xz_scale, y_scale, amplitude, std::nullopt, needed);
  }

private:
  friend class SmearedPerlinNoise;

  struct Coordinates {
    std::array<std::int32_t, 3> cell{};
    std::array<double, 3> relative{};
  };

  [[nodiscard]] Coordinates coordinates(const std::array<double, 3>& point) const noexcept {
    Coordinates result;
    for (std::size_t i = 0; i < 3; ++i) {
      const double shifted = wrap(point[i]) + table_.offsets()[i];
      result.cell[i] = perlin_detail::floor_i32(shifted);
      result.relative[i] = shifted - static_cast<double>(result.cell[i]);
    }
    return result;
  }

  [[nodiscard]] std::array<std::size_t, 8> gradient_indices_at(std::int32_t p, std::int32_t q,
                                                               std::int32_t cell_y,
                                                               std::int32_t cell_z) const noexcept {
    const auto lower = table_.permute(perlin_detail::wrapping_add(p, cell_y));
    const auto upper = table_.permute(
        perlin_detail::wrapping_add(perlin_detail::wrapping_add(p, cell_y), 1));
    const auto lower_x = table_.permute(perlin_detail::wrapping_add(q, cell_y));
    const auto upper_x = table_.permute(
        perlin_detail::wrapping_add(perlin_detail::wrapping_add(q, cell_y), 1));
    const std::array<std::int32_t, 8> rows{lower, lower_x, upper, upper_x,
                                           lower, lower_x, upper, upper_x};
    std::array<std::size_t, 8> indices{};
    for (std::size_t i = 0; i < indices.size(); ++i) {
      const auto mixed = perlin_detail::wrapping_add(
          perlin_detail::wrapping_add(rows[i], cell_z), static_cast<std::int32_t>(i / 4));
      indices[i] = static_cast<std::size_t>(table_.permute(mixed) & 15);
    }
    return indices;
  }

  [[nodiscard]] std::array<std::array<float, 3>, 8> gradients_at(std::int32_t p, std::int32_t q,
                                                                 std::int32_t cell_y,
                                                                 std::int32_t cell_z) const noexcept {
    const auto indices = gradient_indices_at(p, q, cell_y, cell_z);
    std::array<std::array<float, 3>, 8> gradients{};
    for (std::size_t i = 0; i < gradients.size(); ++i) {
      gradients[i] = perlin_detail::kPerlinGradients[indices[i]];
    }
    return gradients;
  }

  [[nodiscard]] std::array<std::array<float, 3>, 8> gradients(
      const std::array<std::int32_t, 3>& cell) const noexcept {
    return gradients_at(table_.permute(cell[0]),
                        table_.permute(perlin_detail::wrapping_add(cell[0], 1)), cell[1], cell[2]);
  }

  [[nodiscard]] static std::array<float, 8> corner_values(
      const std::array<std::array<float, 3>, 8>& gradients,
      const std::array<float, 3>& point) noexcept {
    std::array<float, 8> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
      const std::array<float, 3> delta{perlin_detail::sub(point[0], static_cast<float>(i & 1)),
                                       perlin_detail::sub(point[1], static_cast<float>((i >> 1) & 1)),
                                       perlin_detail::sub(point[2], static_cast<float>((i >> 2) & 1))};
      values[i] = perlin_detail::dot(gradients[i], delta);
    }
    return values;
  }

  [[nodiscard]] float sample(const std::array<std::int32_t, 3>& cell,
                             const std::array<float, 3>& point, float interpolation_y) const noexcept {
    const auto values = corner_values(gradients(cell), point);
    return perlin_detail::lerp3({perlin_detail::smoothstep(point[0]),
                                 perlin_detail::smoothstep(interpolation_y),
                                 perlin_detail::smoothstep(point[2])},
                                values);
  }

  // One column's XZ dot products and Y gradients by XZ corner and gradient.
  struct CornerTerms {
    std::array<std::array<std::array<float, 2>, 16>, 4> data{};

    CornerTerms(float dx, float dz) noexcept {
      for (std::size_t corner = 0; corner < 4; ++corner) {
        for (std::size_t gradient = 0; gradient < 16; ++gradient) {
          const auto& g = perlin_detail::kPerlinGradients[gradient];
          const auto x = perlin_detail::sub(dx, static_cast<float>(corner & 1));
          const auto z = perlin_detail::sub(dz, static_cast<float>(corner >> 1));
          data[corner][gradient] = {perlin_detail::add(perlin_detail::mul(g[0], x),
                                                       perlin_detail::mul(g[2], z)),
                                    g[1]};
        }
      }
    }

    [[nodiscard]] std::array<float, 2> get(std::size_t corner, std::size_t gradient) const noexcept {
      return data[(corner & 1) | ((corner >> 1) & 2)][gradient & 15];
    }
  };

  // BATCH=false evaluates one Y at a time: the reference the batched loop is
  // tested against. Each lane performs the same operations in the same order.
  template <bool BATCH>
  [[nodiscard]] PerlinDensityResult add_volume(std::span<float> buffer,
                                               const DensityVolume& volume, double xz_scale,
                                               double y_scale, float amplitude,
                                               std::optional<double> fudge_y_scale,
                                               std::span<const std::uint64_t> needed) const {
    if (buffer.size() < volume.size()) return DensityError::BufferTooShort;
    const auto sizes = volume.sizes();
    const std::size_t size_x = sizes[0];
    const std::size_t size_y = sizes[1];
    const std::size_t size_z = sizes[2];
    std::span<const std::uint64_t> wanted_mask = needed;
    if (size_y > 64 || wanted_mask.size() < size_x * size_z) wanted_mask = {};

    std::array<std::int32_t, perlin_detail::kStackY> stack_cells{};
    std::array<float, perlin_detail::kStackY> stack_fades{};
    std::array<float, perlin_detail::kStackY> stack_offsets{};
    std::vector<std::int32_t> heap_cells;
    std::vector<float> heap_fades;
    std::vector<float> heap_offsets;
    std::span<std::int32_t> cells;
    std::span<float> fades;
    std::span<float> offsets;
    if (size_y <= perlin_detail::kStackY) {
      cells = std::span<std::int32_t>(stack_cells).first(size_y);
      fades = std::span<float>(stack_fades).first(size_y);
      offsets = std::span<float>(stack_offsets).first(size_y);
    } else {
      heap_cells.resize(size_y);
      heap_fades.resize(size_y);
      heap_offsets.resize(size_y);
      cells = std::span<std::int32_t>(heap_cells);
      fades = std::span<float>(heap_fades);
      offsets = std::span<float>(heap_offsets);
    }
    for (std::size_t y = 0; y < size_y; ++y) {
      const double input_y = static_cast<double>(volume.coordinate(1, y)) * y_scale;
      const double shifted_y = wrap(input_y) + table_.offsets()[1];
      const auto cell = perlin_detail::floor_i32(shifted_y);
      const double dy = shifted_y - static_cast<double>(cell);
      cells[y] = cell;
      fades[y] = perlin_detail::smoothstep(static_cast<float>(dy));
      offsets[y] = fudge_y_scale
                       ? static_cast<float>(dy - perlin_detail::compute_fudge_y(
                                                    input_y, dy, *fudge_y_scale))
                       : static_cast<float>(dy);
    }
    const std::span<const std::int32_t> read_cells(cells);
    const std::span<const float> read_fades(fades);
    const std::span<const float> read_offsets(offsets);

    std::size_t changes = 0;
    for (std::size_t y = 1; y < size_y; ++y) {
      if (read_cells[y - 1] != read_cells[y]) ++changes;
    }
    const bool tabulate = BATCH && changes >= perlin_detail::kTabulateChanges;

    std::size_t index = 0;
    for (std::size_t z = 0; z < size_z; ++z) {
      const double shifted_z =
          wrap(static_cast<double>(volume.coordinate(2, z)) * xz_scale) + table_.offsets()[2];
      const auto cell_z = perlin_detail::floor_i32(shifted_z);
      const auto dz = static_cast<float>(shifted_z - static_cast<double>(cell_z));
      const auto fade_z = perlin_detail::smoothstep(dz);
      for (std::size_t x = 0; x < size_x; ++x) {
        std::optional<std::uint64_t> wanted;
        if (!wanted_mask.empty()) wanted = wanted_mask[x + z * size_x];
        if (wanted.has_value() && *wanted == 0) {
          index += size_y;
          continue;
        }
        const double shifted_x =
            wrap(static_cast<double>(volume.coordinate(0, x)) * xz_scale) + table_.offsets()[0];
        const auto cell_x = perlin_detail::floor_i32(shifted_x);
        const auto dx = static_cast<float>(shifted_x - static_cast<double>(cell_x));
        const auto fade_x = perlin_detail::smoothstep(dx);
        const auto p = table_.permute(cell_x);
        const auto q = table_.permute(perlin_detail::wrapping_add(cell_x, 1));
        std::optional<CornerTerms> terms;
        if (tabulate) terms.emplace(dx, dz);
        auto previous_y = std::numeric_limits<std::int32_t>::min();
        std::array<float, 8> xz_dots{};
        std::array<float, 8> y_gradients{};
        std::span<float> column = buffer.subspan(index, size_y);
        std::size_t y = 0;
        while (y < size_y) {
          if (wanted.has_value() && ((*wanted >> y) & 1ULL) == 0) {
            ++y;
            continue;
          }
          const auto cell = read_cells[y];
          if (terms.has_value() && y + 4 <= size_y &&
              read_cells[y] != read_cells[y + 1] && read_cells[y + 1] != read_cells[y + 2] &&
              read_cells[y + 2] != read_cells[y + 3]) {
            std::array<std::array<std::size_t, 8>, 4> indices{};
            for (std::size_t lane = 0; lane < 4; ++lane) {
              indices[lane] = gradient_indices_at(p, q, read_cells[y + lane], cell_z);
            }
            add_four(column.subspan(y, 4), read_offsets.subspan(y, 4), read_fades.subspan(y, 4),
                     [&](std::size_t i, std::size_t lane) {
                       return terms->get(i, indices[lane][i]);
                     },
                     fade_x, fade_z, amplitude);
            y += 4;
            continue;
          }
          if (previous_y != cell) {
            if (terms.has_value()) {
              const auto indices = gradient_indices_at(p, q, cell, cell_z);
              for (std::size_t i = 0; i < 8; ++i) {
                const auto term = terms->get(i, indices[i]);
                xz_dots[i] = term[0];
                y_gradients[i] = term[1];
              }
            } else {
              const auto gradients = gradients_at(p, q, cell, cell_z);
              for (std::size_t i = 0; i < 8; ++i) {
                xz_dots[i] = perlin_detail::add(
                    perlin_detail::mul(gradients[i][0],
                                       perlin_detail::sub(dx, static_cast<float>(i & 1))),
                    perlin_detail::mul(gradients[i][2],
                                       perlin_detail::sub(dz, static_cast<float>((i >> 2) & 1))));
                y_gradients[i] = gradients[i][1];
              }
            }
            previous_y = cell;
          }
          if constexpr (BATCH) {
            if (y + 4 <= size_y && read_cells[y + 1] == cell && read_cells[y + 2] == cell &&
                read_cells[y + 3] == cell) {
              add_four(column.subspan(y, 4), read_offsets.subspan(y, 4), read_fades.subspan(y, 4),
                       [&](std::size_t i, std::size_t /*lane*/) {
                         return std::array<float, 2>{xz_dots[i], y_gradients[i]};
                       },
                       fade_x, fade_z, amplitude);
              y += 4;
              continue;
            }
          }
          const auto dy = read_offsets[y];
          std::array<float, 8> values{};
          for (std::size_t i = 0; i < 8; ++i) {
            values[i] = perlin_detail::add(
                xz_dots[i], perlin_detail::mul(
                                y_gradients[i],
                                perlin_detail::sub(dy, static_cast<float>((i >> 1) & 1))));
          }
          column[y] = perlin_detail::add(
              column[y], perlin_detail::mul(
                             amplitude, perlin_detail::lerp3({fade_x, read_fades[y], fade_z}, values)));
          ++y;
        }
        index += size_y;
      }
    }
    return std::nullopt;
  }

  template <class Corner>
  static void add_four(std::span<float> out, std::span<const float> offsets,
                       std::span<const float> fades, Corner&& corner, float fade_x, float fade_z,
                       float amplitude) noexcept {
    std::array<float, 4> dy{};
    std::array<float, 4> fy{};
    for (std::size_t lane = 0; lane < 4; ++lane) {
      dy[lane] = offsets[lane];
      fy[lane] = fades[lane];
    }
    std::array<std::array<float, 4>, 8> values{};
    for (std::size_t i = 0; i < 8; ++i) {
      for (std::size_t lane = 0; lane < 4; ++lane) {
        const auto term = corner(i, lane);
        values[i][lane] = perlin_detail::add(
            term[0], perlin_detail::mul(term[1], perlin_detail::sub(
                                                     dy[lane], static_cast<float>((i >> 1) & 1))));
      }
    }
    for (std::size_t lane = 0; lane < 4; ++lane) {
      std::array<float, 8> lane_values{};
      for (std::size_t i = 0; i < 8; ++i) lane_values[i] = values[i][lane];
      out[lane] = perlin_detail::add(
          out[lane], perlin_detail::mul(
                         amplitude, perlin_detail::lerp3({fade_x, fy[lane], fade_z}, lane_values)));
    }
  }

  GradientTable table_;
};

class SmearedPerlinNoise {
public:
  template <class RandomSource>
  [[nodiscard]] static SmearedPerlinNoise create(RandomSource& random, double fudge_y_scale) {
    return SmearedPerlinNoise(PerlinNoise::create(random), fudge_y_scale);
  }

  [[nodiscard]] const GradientTable& table() const noexcept { return base_.table(); }

  [[nodiscard]] std::variant<std::array<float, 2>, NanRange> range() const noexcept {
    const auto bound = static_cast<float>(std::abs(fudge_y_scale_) + 2.0);
    if (std::isnan(bound)) return NanRange{};
    return std::array<float, 2>{-bound, bound};
  }

  [[nodiscard]] float get2(double x, double z) const noexcept {
    return get3(wrap(x), 0.0, wrap(z));
  }

  [[nodiscard]] float get3(double x, double y, double z) const noexcept {
    const auto coordinates = base_.coordinates({x, y, z});
    const auto fudge =
        perlin_detail::compute_fudge_y(y, coordinates.relative[1], fudge_y_scale_);
    const std::array<float, 3> point{
        static_cast<float>(coordinates.relative[0]),
        static_cast<float>(coordinates.relative[1] - fudge),
        static_cast<float>(coordinates.relative[2]),
    };
    return base_.sample(coordinates.cell, point, static_cast<float>(coordinates.relative[1]));
  }

  // Inherited: samples the unsmeared field, as vanilla does.
  [[nodiscard]] float noise_with_derivative(double x, double y, double z,
                                            std::array<float, 3>& derivative) const noexcept {
    return base_.noise_with_derivative(x, y, z, derivative);
  }

  [[nodiscard]] PerlinDensityResult add_to_volume(std::span<float> buffer,
                                                  const DensityVolume& volume, double xz_scale,
                                                  double y_scale, float amplitude) const {
    return base_.add_volume<true>(buffer, volume, xz_scale, y_scale, amplitude, fudge_y_scale_, {});
  }

  [[nodiscard]] PerlinDensityResult add_to_needed(std::span<float> buffer,
                                                  const DensityVolume& volume, double xz_scale,
                                                  double y_scale, float amplitude,
                                                  std::span<const std::uint64_t> needed) const {
    return base_.add_volume<true>(buffer, volume, xz_scale, y_scale, amplitude, fudge_y_scale_,
                                  needed);
  }

private:
  SmearedPerlinNoise(PerlinNoise base, double fudge_y_scale)
      : base_(std::move(base)), fudge_y_scale_(fudge_y_scale) {}

  PerlinNoise base_;
  double fudge_y_scale_;
};

} // namespace facile::core
