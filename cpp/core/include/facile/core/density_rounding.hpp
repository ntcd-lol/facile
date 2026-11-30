#pragma once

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
#include <utility>
#include <vector>

namespace facile::core {

enum class DensityAxis : std::size_t { X = 0, Y = 1, Z = 2 };

// Rust's SampleError::Volume(DensityError) is kept as one enumerator: the
// rounding sampler only produces it for DensityError::BufferTooShort.
enum class SampleError {
  Volume,
  ZeroGradientPeriod,
  ExactBufferSizeRequired,
  CacheIdOutOfRange,
  RecursiveCache,
  SurfaceRequiresSingleLayer,
  SurfaceSearchOverflow,
};

struct SampleResult {
  float value = 0.0f;
  std::optional<SampleError> error;

  [[nodiscard]] static SampleResult ok(float v) noexcept { return SampleResult{v, std::nullopt}; }
  [[nodiscard]] static SampleResult fail(SampleError e) noexcept { return SampleResult{0.0f, e}; }
};

// Nullopt means success, matching Result<(), SampleError>.
using VolumeResult = std::optional<SampleError>;

class DensityVolume {
 public:
  static std::optional<DensityVolume> make(std::array<std::int32_t, 3> sizes,
                                           std::array<std::int32_t, 3> minimum,
                                           std::array<std::int32_t, 3> steps) {
    std::array<std::size_t, 3> dimensions{};
    for (std::size_t i = 0; i < 3; ++i) {
      if (sizes[i] <= 0 || steps[i] <= 0) return std::nullopt;
      dimensions[i] = static_cast<std::size_t>(sizes[i]);
    }
    std::size_t size = 1;
    for (std::size_t dimension : dimensions) {
      if (dimension > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) / size)
        return std::nullopt;
      size *= dimension;
    }
    return DensityVolume{dimensions, minimum, steps, size};
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const noexcept { return sizes_; }
  [[nodiscard]] std::array<std::int32_t, 3> minimum() const noexcept { return minimum_; }
  [[nodiscard]] std::array<std::int32_t, 3> steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::optional<std::int32_t> block(DensityAxis axis, std::size_t index) const noexcept {
    const auto a = static_cast<std::size_t>(axis);
    if (index >= sizes_[a]) return std::nullopt;
    return coordinate(axis, index);
  }

 private:
  DensityVolume(std::array<std::size_t, 3> dimensions, std::array<std::int32_t, 3> minimum,
                std::array<std::int32_t, 3> steps, std::size_t size)
      : sizes_(dimensions), minimum_(minimum), steps_(steps), size_(size) {}

  [[nodiscard]] std::int32_t coordinate(DensityAxis axis, std::size_t index) const noexcept {
    const auto a = static_cast<std::size_t>(axis);
    // Java i32 wrapping multiply and add.
    const std::uint32_t bits =
        static_cast<std::uint32_t>(minimum_[a]) +
        static_cast<std::uint32_t>(static_cast<std::int32_t>(index)) *
            static_cast<std::uint32_t>(steps_[a]);
    return std::bit_cast<std::int32_t>(bits);
  }

  std::array<std::size_t, 3> sizes_{};
  std::array<std::int32_t, 3> minimum_{};
  std::array<std::int32_t, 3> steps_{};
  std::size_t size_ = 0;
};

[[nodiscard]] inline VolumeResult check_buffer(std::span<const float> buffer, DensityVolume volume) {
  if (buffer.size() < volume.size()) return SampleError::Volume;
  return std::nullopt;
}

[[nodiscard]] inline VolumeResult check_exact_buffer(std::span<const float> buffer,
                                                     DensityVolume volume) {
  if (auto error = check_buffer(buffer, volume)) return error;
  if (buffer.size() != volume.size()) return SampleError::ExactBufferSizeRequired;
  return std::nullopt;
}

// Flat layout is Z, X, Y with Y innermost.
template <class F>
VolumeResult visit(DensityVolume volume, F&& cell) {
  const auto sizes = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sizes[2]; ++z) {
    const auto bz = volume.block(DensityAxis::Z, z);
    for (std::size_t x = 0; x < sizes[0]; ++x) {
      const auto bx = volume.block(DensityAxis::X, x);
      for (std::size_t y = 0; y < sizes[1]; ++y) {
        const auto by = volume.block(DensityAxis::Y, y);
        if (auto error = cell(index, std::array<std::int32_t, 3>{*bx, *by, *bz})) return error;
        ++index;
      }
    }
  }
  return std::nullopt;
}

class SamplerContext {
 public:
  // Scratch buffers are pooled per worker, never shared between samplers.
  template <class F>
  auto with_buffer(std::size_t size, F&& sample)
      -> decltype(sample(*this, std::declval<std::span<float>&>())) {
    std::vector<float> buffer;
    if (!scratch_.empty()) {
      buffer = std::move(scratch_.back());
      scratch_.pop_back();
    }
    buffer.resize(size, 0.0f);
    std::span<float> view(buffer.data(), buffer.size());
    auto result = sample(*this, view);
    scratch_.push_back(std::move(buffer));
    return result;
  }

  void clear_scratch() noexcept { scratch_.clear(); }

 private:
  std::vector<std::vector<float>> scratch_;
};

class DensitySampler {
 public:
  virtual ~DensitySampler() = default;

  [[nodiscard]] virtual SampleResult sample_value(
      SamplerContext&, const std::array<std::int32_t, 3>& position) const = 0;

  [[nodiscard]] virtual VolumeResult sample_volume(SamplerContext& context,
                                                   std::span<float> buffer,
                                                   DensityVolume volume) const {
    if (auto error = check_buffer(buffer, volume)) return error;
    return visit(volume, [&](std::size_t index,
                             std::array<std::int32_t, 3> position) -> VolumeResult {
      auto sampled = sample_value(context, position);
      if (sampled.error) return sampled.error;
      buffer[index] = sampled.value;
      return std::nullopt;
    });
  }
};

enum class RoundMode { Floor, Round, Ceil, Truncate };

namespace density_rounding_detail {

// Rust's `f32 as i32` conversion: NaN -> 0, out of range saturates, otherwise
// truncates toward zero. A direct C++ cast is undefined outside that range.
[[nodiscard]] inline std::int32_t saturating_i32(float value) noexcept {
  if (std::isnan(value)) return 0;
  if (value >= 2147483648.0f) return std::numeric_limits<std::int32_t>::max();
  if (value <= -2147483648.0f) return std::numeric_limits<std::int32_t>::min();
  return static_cast<std::int32_t>(value);
}

}  // namespace density_rounding_detail

[[nodiscard]] inline float round_mode_integer(RoundMode mode, float value) noexcept {
  switch (mode) {
    case RoundMode::Floor:
      return static_cast<float>(std::floor(static_cast<double>(value)));
    case RoundMode::Ceil:
      return static_cast<float>(std::ceil(static_cast<double>(value)));
    case RoundMode::Truncate:
      // Zero (including -0.0) takes the ceil branch, as in the Rust `value > 0.0` test.
      return static_cast<float>(value > 0.0f ? std::floor(static_cast<double>(value))
                                             : std::ceil(static_cast<double>(value)));
    case RoundMode::Round: {
      // Java Math.round(float): ties toward +infinity, NaN -> 0, saturated i32.
      const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
      const std::int32_t shift = 149 - static_cast<std::int32_t>((bits >> 23) & 0xffu);
      std::int32_t rounded = 0;
      if (shift >= 0 && shift < 32) {
        std::int32_t significand =
            static_cast<std::int32_t>((bits & 0x7fffffu) | 0x800000u);
        if ((bits & 0x80000000u) != 0u) significand = -significand;
        rounded = ((significand >> shift) + 1) >> 1;
      } else {
        rounded = density_rounding_detail::saturating_i32(value);
      }
      return static_cast<float>(rounded);
    }
  }
  return 0.0f;
}

[[nodiscard]] inline float round_mode_apply(RoundMode mode, float input, float multiple) noexcept {
  if (multiple == 0.0f) return input;
  return round_mode_integer(mode, input / multiple) * multiple;
}

struct RoundSampler final : DensitySampler {
  RoundMode mode;
  std::shared_ptr<const DensitySampler> input;
  // A missing multiple selects the literal-one specialization; a supplied
  // sampler is evaluated even when it yields zero or one.
  std::shared_ptr<const DensitySampler> multiple;

  RoundSampler(RoundMode mode_, std::shared_ptr<const DensitySampler> input_,
               std::shared_ptr<const DensitySampler> multiple_ = {})
      : mode(mode_), input(std::move(input_)), multiple(std::move(multiple_)) {}

  [[nodiscard]] SampleResult sample_value(
      SamplerContext& context, const std::array<std::int32_t, 3>& position) const override {
    auto sampled = input->sample_value(context, position);
    if (sampled.error) return sampled;
    if (multiple) {
      auto sampled_multiple = multiple->sample_value(context, position);
      if (sampled_multiple.error) return sampled_multiple;
      return SampleResult::ok(round_mode_apply(mode, sampled.value, sampled_multiple.value));
    }
    return SampleResult::ok(round_mode_integer(mode, sampled.value));
  }

  [[nodiscard]] VolumeResult sample_volume(SamplerContext& context, std::span<float> buffer,
                                           DensityVolume volume) const override {
    if (auto error = multiple ? check_exact_buffer(buffer, volume) : check_buffer(buffer, volume))
      return error;
    if (auto error = input->sample_volume(context, buffer, volume)) return error;
    if (multiple) {
      return context.with_buffer(volume.size(), [&](SamplerContext& inner,
                                                    std::span<float> scratch) -> VolumeResult {
        if (auto error = multiple->sample_volume(inner, scratch, volume)) return error;
        // Rust zips the two buffers: the tail of a longer output is untouched.
        const std::size_t count = std::min(buffer.size(), scratch.size());
        for (std::size_t i = 0; i < count; ++i)
          buffer[i] = round_mode_apply(mode, buffer[i], scratch[i]);
        return std::nullopt;
      });
    }
    // Without a multiple Rust rounds the whole output slice, including its tail.
    for (float& value : buffer) value = round_mode_integer(mode, value);
    return std::nullopt;
  }
};

}  // namespace facile::core
