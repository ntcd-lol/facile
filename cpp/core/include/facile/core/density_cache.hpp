#pragma once

#include "facile/core/position.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace facile::core::density_cache {

using Position = std::array<std::int32_t, 3>;

enum class Axis : std::size_t { X = 0, Y = 1, Z = 2 };

enum class DensityError : std::uint8_t {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

// Rust's SampleError::Volume(DensityError) keeps the inner error; the other
// variants carry no payload.
enum class SampleErrorKind : std::uint8_t {
  Volume,
  ZeroGradientPeriod,
  ExactBufferSizeRequired,
  CacheIdOutOfRange,
  RecursiveCache,
  SurfaceRequiresSingleLayer,
  SurfaceSearchOverflow,
};

struct SampleError {
  SampleErrorKind kind = SampleErrorKind::RecursiveCache;
  DensityError volume = DensityError::BufferTooShort;

  [[nodiscard]] static constexpr SampleError from_volume(DensityError error) noexcept {
    return SampleError{SampleErrorKind::Volume, error};
  }
  [[nodiscard]] static constexpr SampleError plain(SampleErrorKind kind) noexcept {
    return SampleError{kind, DensityError::BufferTooShort};
  }

  friend bool operator==(const SampleError&, const SampleError&) = default;
};

inline constexpr SampleError kBufferTooShort = SampleError::from_volume(DensityError::BufferTooShort);
inline constexpr SampleError kExactBufferSizeRequired =
    SampleError::plain(SampleErrorKind::ExactBufferSizeRequired);
inline constexpr SampleError kCacheIdOutOfRange = SampleError::plain(SampleErrorKind::CacheIdOutOfRange);
inline constexpr SampleError kRecursiveCache = SampleError::plain(SampleErrorKind::RecursiveCache);
inline constexpr SampleError kZeroGradientPeriod = SampleError::plain(SampleErrorKind::ZeroGradientPeriod);

struct SampleValueResult {
  std::optional<float> value;
  std::optional<SampleError> error;

  [[nodiscard]] bool ok() const noexcept { return !error.has_value(); }
};

[[nodiscard]] inline SampleValueResult sample_value_ok(float value) {
  return SampleValueResult{value, std::nullopt};
}
[[nodiscard]] inline SampleValueResult sample_value_error(SampleError error) {
  return SampleValueResult{std::nullopt, error};
}

namespace detail {

[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

} // namespace detail

// Defined after DensityVolume: std::optional<DensityVolume> needs a complete T.
struct DensityVolumeResult;

// Bounded strided volume with Z, X, Y (Y innermost) flat layout.
class DensityVolume {
 public:
  using Sizes = std::array<std::size_t, 3>;
  using Coordinates = Position;

  [[nodiscard]] static DensityVolumeResult make(Coordinates sizes, Coordinates minimum,
                                                Coordinates steps) noexcept;

  [[nodiscard]] Sizes sizes() const noexcept { return sizes_; }
  [[nodiscard]] Coordinates minimum() const noexcept { return minimum_; }
  [[nodiscard]] Coordinates steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::optional<std::size_t> index(Sizes position) const noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
      if (position[i] >= sizes_[i]) return std::nullopt;
    }
    return position[1] + (position[0] + position[2] * sizes_[0]) * sizes_[1];
  }

  [[nodiscard]] std::optional<std::int32_t> block(Axis axis, std::size_t index) const noexcept {
    const auto i = static_cast<std::size_t>(axis);
    if (index >= sizes_[i]) return std::nullopt;
    return coordinate(i, index);
  }

  // Exact lattice samples only; coordinates between samples are cache misses.
  [[nodiscard]] std::optional<std::size_t> index_of_block(Coordinates position) const noexcept {
    Coordinates relative{};
    for (std::size_t i = 0; i < 3; ++i) {
      relative[i] = detail::wrapping_sub(position[i], minimum_[i]);
    }
    for (std::size_t i = 0; i < 3; ++i) {
      const auto extent = detail::wrapping_mul(static_cast<std::int32_t>(sizes_[i]), steps_[i]);
      if (relative[i] < 0 || relative[i] >= extent || relative[i] % steps_[i] != 0) {
        return std::nullopt;
      }
    }
    Sizes sample{};
    for (std::size_t i = 0; i < 3; ++i) {
      sample[i] = static_cast<std::size_t>(relative[i] / steps_[i]);
    }
    return index(sample);
  }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const noexcept {
    const auto index_i32 = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(index));
    return detail::wrapping_add(minimum_[axis], detail::wrapping_mul(index_i32, steps_[axis]));
  }

  friend bool operator==(const DensityVolume&, const DensityVolume&) = default;

 private:
  DensityVolume(Sizes sizes, Coordinates minimum, Coordinates steps, std::size_t size) noexcept
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  Sizes sizes_{};
  Coordinates minimum_{};
  Coordinates steps_{};
  std::size_t size_ = 0;
};

struct DensityVolumeResult {
  std::optional<DensityVolume> value;
  std::optional<DensityError> error;

  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

inline DensityVolumeResult DensityVolume::make(Coordinates sizes, Coordinates minimum,
                                               Coordinates steps) noexcept {
  for (auto value : sizes) {
    if (value <= 0) return {std::nullopt, DensityError::NonpositiveDimensions};
  }
  for (auto value : steps) {
    if (value <= 0) return {std::nullopt, DensityError::NonpositiveSteps};
  }
  Sizes positive_sizes{};
  std::size_t total = 1;
  const auto limit = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  for (std::size_t i = 0; i < 3; ++i) {
    const auto dim = static_cast<std::size_t>(sizes[i]);
    positive_sizes[i] = dim;
    if (total > limit / dim) return {std::nullopt, DensityError::VolumeTooLarge};
    total *= dim;
  }
  return {DensityVolume(positive_sizes, minimum, steps, total), std::nullopt};
}

class DensitySampler;
class CachingDensitySampler;
using DensitySamplerPtr = std::shared_ptr<const DensitySampler>;

namespace detail {

[[nodiscard]] inline std::optional<SampleError> check_buffer(std::span<const float> buffer,
                                                             const DensityVolume& volume) {
  if (buffer.size() < volume.size()) return kBufferTooShort;
  return std::nullopt;
}

[[nodiscard]] inline std::optional<SampleError> check_exact_buffer(std::span<const float> buffer,
                                                                   const DensityVolume& volume) {
  if (auto error = check_buffer(buffer, volume)) return error;
  if (buffer.size() != volume.size()) return kExactBufferSizeRequired;
  return std::nullopt;
}

} // namespace detail

struct CacheCell {
  std::optional<DensityVolume> volume;
  std::vector<float> buffer;
  std::int64_t value_key = 0;
  float value = std::numeric_limits<float>::quiet_NaN();
  bool active = false;
};

class SamplerContext {
 public:
  SamplerContext() = default;

  [[nodiscard]] static SamplerContext cached() {
    SamplerContext context;
    context.caches_.emplace();
    return context;
  }

  // Far previews evaluate only the supplied lattice; this flag is retained for
  // samplers that distinguish dense strided volumes from sparse evaluations.
  [[nodiscard]] static SamplerContext sparse() {
    SamplerContext context = cached();
    context.sparse_ = true;
    return context;
  }

  [[nodiscard]] SamplerContext with_planes() const {
    SamplerContext context = *this;
    context.planes_ = true;
    return context;
  }

  void clear_caches() {
    if (caches_) caches_->clear();
  }

  void reset() {
    clear_caches();
    // planes is kept enabled, like Rust's reset; only its stored slices go.
  }

  [[nodiscard]] bool is_sparse() const noexcept { return sparse_; }
  [[nodiscard]] bool planes_enabled() const noexcept { return planes_; }
  [[nodiscard]] bool caches_enabled() const noexcept { return caches_.has_value(); }
  [[nodiscard]] std::size_t cache_count() const noexcept { return caches_ ? caches_->size() : 0; }

 private:
  friend class CachingDensitySampler;

  std::optional<std::vector<CacheCell>> caches_;
  bool sparse_ = false;
  bool planes_ = false;

  // Rust's prepare_cache: disabled is a normal pass-through, re-entry is an error.
  [[nodiscard]] std::optional<SampleError> prepare_cache(std::size_t id, bool& enabled) {
    if (!caches_) {
      enabled = false;
      return std::nullopt;
    }
    auto& caches = *caches_;
    if (id >= caches.size()) {
      caches.resize((id + 16) & ~static_cast<std::size_t>(15));
    }
    if (caches[id].active) return kRecursiveCache;
    enabled = true;
    return std::nullopt;
  }

  [[nodiscard]] CacheCell& cell(std::size_t id) { return (*caches_)[id]; }
};

class DensitySampler {
 public:
  virtual ~DensitySampler() = default;

  [[nodiscard]] virtual SampleValueResult sample_value(SamplerContext& context, Position position) const = 0;

  [[nodiscard]] virtual std::optional<SampleError> sample_volume(SamplerContext& context,
                                                                 std::span<float> buffer,
                                                                 const DensityVolume& volume) const {
    if (auto error = detail::check_buffer(buffer, volume)) return error;
    const auto sizes = volume.sizes();
    std::size_t index = 0;
    for (std::size_t z = 0; z < sizes[2]; ++z) {
      const auto bz = volume.block(Axis::Z, z).value_or(0);
      for (std::size_t x = 0; x < sizes[0]; ++x) {
        const auto bx = volume.block(Axis::X, x).value_or(0);
        for (std::size_t y = 0; y < sizes[1]; ++y) {
          const auto by = volume.block(Axis::Y, y).value_or(0);
          auto result = sample_value(context, Position{bx, by, bz});
          if (!result.ok()) return result.error;
          buffer[index++] = result.value.value_or(0.0f);
        }
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] virtual std::vector<DensitySamplerPtr> pointwise_inputs() const { return {}; }
};

// Defined after the class: std::optional<CachingDensitySampler> needs a complete T.
struct CachingDensitySamplerResult;

// A compiled acyclic cache node. IDs are shared only for the same function.
class CachingDensitySampler final : public DensitySampler {
 public:
  [[nodiscard]] static CachingDensitySamplerResult make(std::size_t id, DensitySamplerPtr input);

  [[nodiscard]] std::size_t id() const noexcept { return id_; }

  [[nodiscard]] SampleValueResult sample_value(SamplerContext& context, Position position) const override;

  [[nodiscard]] std::optional<SampleError> sample_volume(SamplerContext& context, std::span<float> buffer,
                                                         const DensityVolume& volume) const override;

  [[nodiscard]] std::vector<DensitySamplerPtr> pointwise_inputs() const override { return {input_}; }

 private:
  CachingDensitySampler(std::size_t id, DensitySamplerPtr input) : id_(id), input_(std::move(input)) {}

  std::size_t id_ = 0;
  DensitySamplerPtr input_;
};

struct CachingDensitySamplerResult {
  std::optional<CachingDensitySampler> value;
  std::optional<SampleError> error;

  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

inline CachingDensitySamplerResult CachingDensitySampler::make(std::size_t id, DensitySamplerPtr input) {
  if (id > 65535) return {std::nullopt, kCacheIdOutOfRange};
  if (!input) throw std::invalid_argument("CachingDensitySampler requires an input sampler");
  return {CachingDensitySampler(id, std::move(input)), std::nullopt};
}

inline SampleValueResult CachingDensitySampler::sample_value(SamplerContext& context,
                                                             Position position) const {
  bool enabled = false;
  if (auto error = context.prepare_cache(id_, enabled)) return sample_value_error(*error);
  if (!enabled) return input_->sample_value(context, position);

  // Vanilla's packed position truncates to 26/12/26 bits, so distant aliases hit.
  const auto key = BlockPos(position[0], position[1], position[2]).pack();
  CacheCell& cell = context.cell(id_);
  if (cell.value_key == key && !std::isnan(cell.value)) return sample_value_ok(cell.value);
  if (cell.volume) {
    if (const auto index = cell.volume->index_of_block(position)) {
      return sample_value_ok(cell.buffer[*index]);
    }
  }

  cell.active = true;
  auto result = input_->sample_value(context, position);
  // The child may have grown the cache vector; never keep the old reference.
  CacheCell& restored = context.cell(id_);
  restored.active = false;
  if (result.ok()) {
    restored.value_key = key;
    restored.value = result.value.value_or(0.0f);
  }
  return result;
}

inline std::optional<SampleError> CachingDensitySampler::sample_volume(SamplerContext& context,
                                                                       std::span<float> buffer,
                                                                       const DensityVolume& volume) const {
  if (auto error = detail::check_buffer(buffer, volume)) return error;
  bool enabled = false;
  if (auto error = context.prepare_cache(id_, enabled)) return error;
  if (!enabled) return input_->sample_volume(context, buffer, volume);
  if (auto error = detail::check_exact_buffer(buffer, volume)) return error;

  CacheCell& cell = context.cell(id_);
  if (cell.volume && *cell.volume == volume) {
    std::copy(cell.buffer.begin(), cell.buffer.end(), buffer.begin());
    return std::nullopt;
  }

  std::vector<float> cached = std::move(cell.buffer);
  cached.resize(volume.size(), 0.0f);
  // Unwritten values after a failed child stay deterministic (zero-filled).
  std::fill(cached.begin(), cached.end(), 0.0f);
  cell.volume = volume;
  cell.active = true;
  auto result = input_->sample_volume(context, std::span<float>(cached.data(), cached.size()), volume);

  CacheCell& restored = context.cell(id_);
  restored.active = false;
  restored.buffer = std::move(cached);
  if (result) return result;
  std::copy(restored.buffer.begin(), restored.buffer.end(), buffer.begin());
  return std::nullopt;
}

} // namespace facile::core::density_cache

namespace facile::core {
using CachingDensitySampler = density_cache::CachingDensitySampler;
} // namespace facile::core
