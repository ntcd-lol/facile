#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "facile/core/position.hpp"

namespace facile::core {

namespace carving_detail {

[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_shl4(std::int32_t a) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) << 4);
}

inline constexpr std::int32_t kMaskCapacity = 1 << 24;

// `(value as i32)` saturates (NaN -> 0), then steps down for negative fractions.
[[nodiscard]] inline std::int32_t floor_i32(double value) noexcept {
  std::int32_t truncated;
  if (std::isnan(value)) {
    truncated = 0;
  } else if (value >= 2147483647.0) {
    truncated = std::numeric_limits<std::int32_t>::max();
  } else if (value <= -2147483648.0) {
    truncated = std::numeric_limits<std::int32_t>::min();
  } else {
    truncated = static_cast<std::int32_t>(value);
  }
  if (value < static_cast<double>(truncated) && truncated != std::numeric_limits<std::int32_t>::min()) {
    return truncated - 1;
  }
  return truncated;
}

} // namespace carving_detail

enum class CarvingMaskError { InvalidBounds, NegativeIndex, Capacity };

[[nodiscard]] inline std::string_view carving_mask_error_message(CarvingMaskError error) noexcept {
  switch (error) {
    case CarvingMaskError::InvalidBounds: return "carving mask height must be between 1 and 4064";
    case CarvingMaskError::NegativeIndex: return "carving mask index is negative";
    case CarvingMaskError::Capacity: return "carving mask exceeds its bounded bit capacity";
  }
  return {};
}

// Minimal mask needed by the CarverOutput impl: Y-contiguous bits in Y/Z/X order.
class CarvingMask {
public:
  using Error = CarvingMaskError;

  // nullopt is the source's CarvingMaskError::InvalidBounds.
  [[nodiscard]] static std::optional<CarvingMask> make(std::int32_t min_y, std::int32_t max_y) {
    const std::int64_t height = static_cast<std::int64_t>(max_y) - static_cast<std::int64_t>(min_y) + 1;
    if (height < 1 || height > 4064) return std::nullopt;
    CarvingMask mask;
    mask.min_y_ = min_y;
    mask.max_y_ = max_y;
    mask.height_ = static_cast<std::int32_t>(height);
    mask.words_.assign(static_cast<std::size_t>(height) * 4u, 0);
    return mask;
  }

  [[nodiscard]] std::int32_t min_y() const noexcept { return min_y_; }
  [[nodiscard]] std::int32_t max_y() const noexcept { return max_y_; }
  [[nodiscard]] bool is_empty() const noexcept { return used_words_ == 0; }

  [[nodiscard]] std::optional<CarvingMaskError> carve(std::int32_t x, std::int32_t y, std::int32_t z) {
    const std::int32_t index = index_of(x, y, z);
    if (index < 0) return CarvingMaskError::NegativeIndex;
    if (index >= carving_detail::kMaskCapacity) return CarvingMaskError::Capacity;
    const auto bit = static_cast<std::size_t>(index);
    const auto word = bit / 64;
    if (word >= words_.size()) words_.resize(word + 1, 0);
    words_[word] |= std::uint64_t{1} << (bit & 63);
    used_words_ = std::max(used_words_, word + 1);
    return std::nullopt;
  }

  [[nodiscard]] bool contains(std::int32_t x, std::int32_t y, std::int32_t z) const noexcept {
    const std::int32_t index = index_of(x, y, z);
    if (index < 0 || index >= carving_detail::kMaskCapacity) return false;
    const auto bit = static_cast<std::size_t>(index);
    const auto word = bit / 64;
    return word < words_.size() && (words_[word] & (std::uint64_t{1} << (bit & 63))) != 0;
  }

private:
  [[nodiscard]] std::int32_t index_of(std::int32_t x, std::int32_t y, std::int32_t z) const noexcept {
    const auto column = carving_detail::wrapping_add(z, carving_detail::wrapping_shl4(x));
    const auto scaled = carving_detail::wrapping_mul(column, height_);
    return carving_detail::wrapping_add(carving_detail::wrapping_sub(y, min_y_), scaled);
  }

  std::int32_t min_y_ = 0;
  std::int32_t max_y_ = 0;
  std::int32_t height_ = 0;
  std::vector<std::uint64_t> words_;
  std::size_t used_words_ = 0;
};

// Rust's associated Error type; carve() returns nullopt for Ok, or the error.
template <class O>
concept CarverOutput = requires(O& output, std::int32_t x, std::int32_t y, std::int32_t z) {
  typename O::Error;
  { output.min_y() } -> std::convertible_to<std::int32_t>;
  { output.max_y() } -> std::convertible_to<std::int32_t>;
  { output.carve(x, y, z) } -> std::same_as<std::optional<typename O::Error>>;
};

template <class E>
struct CarveError {
  enum class Kind { Output, IterationLimit };

  Kind kind = Kind::IterationLimit;
  std::optional<E> output;

  [[nodiscard]] static CarveError from_output(E error) {
    CarveError result;
    result.kind = Kind::Output;
    result.output = std::move(error);
    return result;
  }
  [[nodiscard]] static CarveError iteration_limit() { return CarveError{}; }

  [[nodiscard]] bool is_iteration_limit() const noexcept { return kind == Kind::IterationLimit; }
  [[nodiscard]] const E* output_error() const noexcept {
    return kind == Kind::Output && output.has_value() ? &*output : nullptr;
  }
};

template <class E>
struct CarveResult {
  bool ok = true;
  std::optional<CarveError<E>> error;

  [[nodiscard]] static CarveResult success() { return CarveResult{}; }
  [[nodiscard]] static CarveResult failure(CarveError<E> error) {
    CarveResult result;
    result.ok = false;
    result.error = std::move(error);
    return result;
  }
  [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

template <class E>
[[nodiscard]] std::string carve_error_message(const CarveError<E>& error) {
  if (error.is_iteration_limit()) return "carver traversal budget exhausted";
  if constexpr (std::is_same_v<E, CarvingMaskError>) {
    return std::string(carving_mask_error_message(*error.output_error()));
  } else {
    return "carver output error";
  }
}

// Tests a cave/canyon path against the target chunk's center. The two thickness
// additions are f32 in the source; distances are doubles.
[[nodiscard]] inline bool can_reach(ChunkPos chunk, double x, double z, std::int32_t step, std::int32_t end,
                                    float thickness) noexcept {
  using carving_detail::wrapping_add;
  using carving_detail::wrapping_shl4;
  using carving_detail::wrapping_sub;
  const double dx = x - static_cast<double>(wrapping_add(wrapping_shl4(chunk.x), 8));
  const double dz = z - static_cast<double>(wrapping_add(wrapping_shl4(chunk.z), 8));
  const double remaining = static_cast<double>(wrapping_sub(end, step));
  const float radius_f = (thickness + 2.0f) + 16.0f;
  const double radius = static_cast<double>(radius_f);
  return dx * dx + dz * dz - remaining * remaining <= radius * radius;
}

// X/Z/descending-Y traversal; lower Y is exclusive and normalized Y uses Y-0.5.
// Each tested cell consumes one budget unit, including cells the predicate skips.
template <class O, class Skip>
[[nodiscard]] CarveResult<typename O::Error> carve_ellipsoid_with_budget(ChunkPos chunk, std::array<double, 3> center,
                                                                        double horizontal, double vertical, O& output,
                                                                        Skip&& skip, std::size_t& remaining) {
  static_assert(CarverOutput<O>, "Output must provide min_y(), max_y() and carve()");
  using E = typename O::Error;
  const auto [x, y, z] = center;
  using carving_detail::wrapping_add;
  using carving_detail::wrapping_shl4;
  using carving_detail::wrapping_sub;

  const auto cx = wrapping_shl4(chunk.x);
  const auto cz = wrapping_shl4(chunk.z);
  const double reach = 16.0 + horizontal * 2.0;
  if (std::fabs(x - static_cast<double>(wrapping_add(cx, 8))) > reach ||
      std::fabs(z - static_cast<double>(wrapping_add(cz, 8))) > reach) {
    return CarveResult<E>::success();
  }

  const auto min_x = std::max(wrapping_sub(wrapping_sub(carving_detail::floor_i32(x - horizontal), cx), 1), 0);
  const auto max_x = std::min(wrapping_sub(carving_detail::floor_i32(x + horizontal), cx), 15);
  const auto min_y = std::max(wrapping_sub(carving_detail::floor_i32(y - vertical), 1), output.min_y());
  const auto max_y = std::min(wrapping_add(carving_detail::floor_i32(y + vertical), 1), output.max_y());
  const auto min_z = std::max(wrapping_sub(wrapping_sub(carving_detail::floor_i32(z - horizontal), cz), 1), 0);
  const auto max_z = std::min(wrapping_sub(carving_detail::floor_i32(z + horizontal), cz), 15);

  for (std::int32_t lx = min_x; lx <= max_x; ++lx) {
    const double nx = (static_cast<double>(wrapping_add(cx, lx)) + 0.5 - x) / horizontal;
    for (std::int32_t lz = min_z; lz <= max_z; ++lz) {
      const double nz = (static_cast<double>(wrapping_add(cz, lz)) + 0.5 - z) / horizontal;
      if (nx * nx + nz * nz >= 1.0) continue;
      std::int32_t by = max_y;
      while (by > min_y) {
        if (remaining == 0) return CarveResult<E>::failure(CarveError<E>::iteration_limit());
        --remaining;
        const double ny = (static_cast<double>(by) - 0.5 - y) / vertical;
        if (!skip(std::array<double, 3>{nx, ny, nz}, by)) {
          if (auto error = output.carve(lx, by, lz)) {
            return CarveResult<E>::failure(CarveError<E>::from_output(std::move(*error)));
          }
        }
        --by;
      }
    }
  }
  return CarveResult<E>::success();
}

template <class O, class Skip>
[[nodiscard]] CarveResult<typename O::Error> carve_ellipsoid(ChunkPos chunk, std::array<double, 3> center,
                                                             double horizontal, double vertical, O& output,
                                                             Skip&& skip) {
  std::size_t remaining = std::size_t{1} << 24;
  return carve_ellipsoid_with_budget(chunk, center, horizontal, vertical, output, std::forward<Skip>(skip), remaining);
}

} // namespace facile::core
