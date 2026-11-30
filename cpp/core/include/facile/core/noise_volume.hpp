#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "facile/core/block_box_iter.hpp" // Axis (Rust: #[repr(usize)] Axis)

namespace facile::core {

enum class DensityError : std::uint8_t {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

[[nodiscard]] constexpr std::string_view density_error_message(DensityError error) noexcept {
  switch (error) {
  case DensityError::NonpositiveDimensions: return "density dimensions must be positive";
  case DensityError::NonpositiveSteps: return "density coordinate steps must be positive";
  case DensityError::VolumeTooLarge: return "density volume exceeds the Java array index domain";
  case DensityError::BufferTooShort: return "density buffer is smaller than its volume";
  }
  return {};
}

namespace density_detail {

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

} // namespace density_detail

struct DensityVolumeResult;

// Bounded strided density volume. Flat layout is Z, X, Y (Y innermost).
// Block coordinate multiplication and addition retain Java's i32 wrapping.
class DensityVolume {
public:
  using Array3 = std::array<std::size_t, 3>;
  using Coords3 = std::array<std::int32_t, 3>;
  using Result = DensityVolumeResult;

  DensityVolume() = delete;

  // Rust's `new` returns Result; `new` is a keyword in C++.
  [[nodiscard]] static Result make(Coords3 sizes, Coords3 minimum, Coords3 steps) noexcept;

  [[nodiscard]] Array3 sizes() const noexcept { return sizes_; }
  [[nodiscard]] Coords3 minimum() const noexcept { return minimum_; }
  [[nodiscard]] Coords3 steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] Coords3 maximum() const noexcept {
    Coords3 out{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      out[axis] = density_detail::wrapping_sub(coordinate(axis, sizes_[axis]), 1);
    }
    return out;
  }

  [[nodiscard]] std::optional<std::size_t> index(Array3 position) const noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
      if (position[i] >= sizes_[i]) return std::nullopt;
    }
    return position[1] + (position[0] + position[2] * sizes_[0]) * sizes_[1];
  }

  [[nodiscard]] std::optional<std::int32_t> block(Axis axis, std::size_t index) const noexcept {
    const auto axis_index = static_cast<std::size_t>(axis);
    if (index >= sizes_[axis_index]) return std::nullopt;
    return coordinate(axis_index, index);
  }

  // Exact lattice samples only; coordinates between samples are cache misses.
  [[nodiscard]] std::optional<std::size_t> index_of_block(Coords3 position) const noexcept {
    Coords3 relative{};
    for (std::size_t i = 0; i < 3; ++i) {
      relative[i] = density_detail::wrapping_sub(position[i], minimum_[i]);
    }
    for (std::size_t i = 0; i < 3; ++i) {
      // The extent wraps too; a negative extent rejects every sample.
      const auto extent = density_detail::wrapping_mul(static_cast<std::int32_t>(sizes_[i]), steps_[i]);
      if (relative[i] < 0 || relative[i] >= extent || relative[i] % steps_[i] != 0) return std::nullopt;
    }
    Array3 sample{};
    for (std::size_t i = 0; i < 3; ++i) {
      sample[i] = static_cast<std::size_t>(relative[i] / steps_[i]);
    }
    return index(sample);
  }

  [[nodiscard]] bool operator==(const DensityVolume&) const = default;

private:
  DensityVolume(Array3 sizes, Coords3 minimum, Coords3 steps, std::size_t size) noexcept
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const noexcept {
    // Rust casts the usize index to i32 before the wrapping multiply/add.
    const auto index_i32 = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(index));
    return density_detail::wrapping_add(minimum_[axis], density_detail::wrapping_mul(index_i32, steps_[axis]));
  }

  Array3 sizes_{};
  Coords3 minimum_{};
  Coords3 steps_{};
  std::size_t size_ = 0;
};

// Result of DensityVolume::make, akin to Rust Result<DensityVolume, DensityError>.
struct DensityVolumeResult {
  std::optional<DensityVolume> value;
  std::optional<DensityError> error;

  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

inline DensityVolumeResult DensityVolume::make(Coords3 sizes, Coords3 minimum, Coords3 steps) noexcept {
  for (std::size_t i = 0; i < 3; ++i) {
    if (sizes[i] <= 0) return {std::nullopt, DensityError::NonpositiveDimensions};
  }
  for (std::size_t i = 0; i < 3; ++i) {
    if (steps[i] <= 0) return {std::nullopt, DensityError::NonpositiveSteps};
  }

  Array3 positive_sizes{};
  std::size_t size = 1;
  for (std::size_t i = 0; i < 3; ++i) {
    const auto dim = static_cast<std::size_t>(sizes[i]);
    positive_sizes[i] = dim;
    if (size > std::numeric_limits<std::size_t>::max() / dim) {
      return {std::nullopt, DensityError::VolumeTooLarge};
    }
    size *= dim;
  }
  if (size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return {std::nullopt, DensityError::VolumeTooLarge};
  }
  return {DensityVolume(positive_sizes, minimum, steps, size), std::nullopt};
}

} // namespace facile::core
