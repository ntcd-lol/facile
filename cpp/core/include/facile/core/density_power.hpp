#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/jmath.hpp"

namespace facile::core {

using DensityPosition = std::array<std::int32_t, 3>;

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

// Rust's SampleError::Volume(DensityError) is flattened here: no sampler in
// this subset produces a wrapped volume error.
enum class SampleError {
  None,
  BufferTooShort,
  ExactBufferSizeRequired,
  ZeroGradientPeriod,
  CacheIdOutOfRange,
  RecursiveCache,
  SurfaceRequiresSingleLayer,
  SurfaceSearchOverflow,
};

template <class T>
struct DensityResult {
  std::optional<T> value;
  std::optional<DensityError> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

struct ValueResult {
  float value = 0.0f;
  std::optional<SampleError> error;
  [[nodiscard]] bool ok() const noexcept { return !error.has_value(); }
};

// nullopt means success, matching Result<(), SampleError>.
using VolumeResult = std::optional<SampleError>;

[[nodiscard]] inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] inline std::int32_t wrapping_sub_i32(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
[[nodiscard]] inline std::int32_t wrapping_mul_i32(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

// Bounded strided density volume; flat layout is Z, X, Y (Y innermost).
class DensityVolume {
 public:
  DensityVolume() = default;

  static DensityResult<DensityVolume> create(std::array<std::int32_t, 3> sizes,
                                             std::array<std::int32_t, 3> minimum,
                                             std::array<std::int32_t, 3> steps) noexcept {
    for (std::int32_t v : sizes) {
      if (v <= 0) return {{}, DensityError::NonpositiveDimensions};
    }
    for (std::int32_t v : steps) {
      if (v <= 0) return {{}, DensityError::NonpositiveSteps};
    }
    std::array<std::size_t, 3> extents{};
    for (std::size_t i = 0; i < 3; ++i) extents[i] = static_cast<std::size_t>(sizes[i]);
    std::size_t count = 1;
    for (std::size_t extent : extents) {
      if (count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) / extent) {
        return {{}, DensityError::VolumeTooLarge};
      }
      count *= extent;
    }
    return {DensityVolume{extents, minimum, steps, count}, std::nullopt};
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const noexcept { return sizes_; }
  [[nodiscard]] std::array<std::int32_t, 3> minimum() const noexcept { return minimum_; }
  [[nodiscard]] std::array<std::int32_t, 3> steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::array<std::int32_t, 3> maximum() const noexcept {
    return {wrapping_sub_i32(coordinate(0, sizes_[0]), 1),
            wrapping_sub_i32(coordinate(1, sizes_[1]), 1),
            wrapping_sub_i32(coordinate(2, sizes_[2]), 1)};
  }

  [[nodiscard]] std::optional<std::size_t> index(std::array<std::size_t, 3> position) const noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
      if (position[i] >= sizes_[i]) return std::nullopt;
    }
    return position[1] + (position[0] + position[2] * sizes_[0]) * sizes_[1];
  }

  [[nodiscard]] std::optional<std::int32_t> block(std::size_t axis, std::size_t cell) const noexcept {
    if (cell >= sizes_[axis]) return std::nullopt;
    return coordinate(axis, cell);
  }

  [[nodiscard]] std::optional<std::size_t> index_of_block(DensityPosition position) const noexcept {
    std::array<std::int32_t, 3> relative{};
    for (std::size_t i = 0; i < 3; ++i) relative[i] = wrapping_sub_i32(position[i], minimum_[i]);
    for (std::size_t i = 0; i < 3; ++i) {
      const std::int32_t extent = wrapping_mul_i32(static_cast<std::int32_t>(sizes_[i]), steps_[i]);
      if (relative[i] < 0 || relative[i] >= extent || relative[i] % steps_[i] != 0) return std::nullopt;
    }
    return index({static_cast<std::size_t>(relative[0] / steps_[0]),
                  static_cast<std::size_t>(relative[1] / steps_[1]),
                  static_cast<std::size_t>(relative[2] / steps_[2])});
  }

 private:
  DensityVolume(std::array<std::size_t, 3> sizes, std::array<std::int32_t, 3> minimum,
                std::array<std::int32_t, 3> steps, std::size_t size) noexcept
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t cell) const noexcept {
    return wrapping_add_i32(minimum_[axis],
                            wrapping_mul_i32(static_cast<std::int32_t>(cell), steps_[axis]));
  }

  std::array<std::size_t, 3> sizes_{};
  std::array<std::int32_t, 3> minimum_{};
  std::array<std::int32_t, 3> steps_{};
  std::size_t size_ = 0;
};

// Worker-owned scratch pool; samplers may be shared, scratch buffers may not.
class SamplerContext {
 public:
  void clear_scratch() noexcept { scratch_.clear(); }

  template <class F>
  auto with_buffer(std::size_t size, F&& fn)
      -> decltype(fn(std::declval<SamplerContext&>(), std::declval<std::span<float>>())) {
    std::vector<float> buffer;
    if (!scratch_.empty()) {
      buffer = std::move(scratch_.back());
      scratch_.pop_back();
    }
    buffer.resize(size, 0.0f);
    auto result = fn(*this, std::span<float>(buffer));
    scratch_.push_back(std::move(buffer));
    return result;
  }

 private:
  std::vector<std::vector<float>> scratch_;
};

[[nodiscard]] inline VolumeResult check_buffer(std::span<const float> buffer, DensityVolume volume) noexcept {
  if (buffer.size() < volume.size()) return SampleError::BufferTooShort;
  return std::nullopt;
}

[[nodiscard]] inline VolumeResult check_exact_buffer(std::span<const float> buffer,
                                                     DensityVolume volume) noexcept {
  if (auto error = check_buffer(buffer, volume)) return error;
  if (buffer.size() != volume.size()) return SampleError::ExactBufferSizeRequired;
  return std::nullopt;
}

template <class F>
VolumeResult visit(DensityVolume volume, F&& cell) {
  const auto sizes = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sizes[2]; ++z) {
    const auto bz = volume.block(2, z);
    for (std::size_t x = 0; x < sizes[0]; ++x) {
      const auto bx = volume.block(0, x);
      for (std::size_t y = 0; y < sizes[1]; ++y) {
        const auto by = volume.block(1, y);
        if (auto error = cell(index, DensityPosition{bx.value(), by.value(), bz.value()})) return error;
        ++index;
      }
    }
  }
  return std::nullopt;
}

class DensitySampler {
 public:
  virtual ~DensitySampler() = default;

  virtual ValueResult sample_value(SamplerContext& context, DensityPosition position) const = 0;

  virtual VolumeResult sample_volume(SamplerContext& context, std::span<float> buffer,
                                     DensityVolume volume) const {
    if (auto error = check_buffer(buffer, volume)) return error;
    return visit(volume, [&](std::size_t index, DensityPosition position) -> VolumeResult {
      auto value = sample_value(context, position);
      if (value.error) return value.error;
      buffer[index] = value.value;
      return std::nullopt;
    });
  }
};

class ConstantSampler final : public DensitySampler {
 public:
  explicit ConstantSampler(float value) noexcept : value_(value) {}

  [[nodiscard]] ValueResult sample_value(SamplerContext&, DensityPosition) const override {
    return {value_, std::nullopt};
  }

  [[nodiscard]] VolumeResult sample_volume(SamplerContext&, std::span<float> buffer,
                                           DensityVolume volume) const override {
    if (auto error = check_buffer(buffer, volume)) return error;
    std::fill(buffer.begin(), buffer.end(), value_);
    return std::nullopt;
  }

 private:
  float value_;
};

// The unary operations compile_constant_exponent can produce.
struct UnarySqrt {};
struct UnarySquare {};
struct UnaryCube {};
struct UnaryReciprocal {};
struct UnaryPowerExponent {
  double exponent;
};
using UnaryOp = std::variant<UnarySqrt, UnarySquare, UnaryCube, UnaryReciprocal, UnaryPowerExponent>;

// Native libm can propagate a NaN base at exponent zero; Java returns one.
[[nodiscard]] inline double java_power(double base, double exponent) noexcept {
  if (exponent == 0.0) return 1.0;
  return jmath::pow(base, exponent);
}

[[nodiscard]] inline float apply_unary(const UnaryOp& operation, float value, bool bulk = false) noexcept {
  return std::visit(
      [value, bulk](const auto& op) -> float {
        (void)bulk;  // None of these operations diverges between scalar and bulk paths.
        using Op = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<Op, UnarySqrt>) {
          return static_cast<float>(std::sqrt(static_cast<double>(value)));
        } else if constexpr (std::is_same_v<Op, UnarySquare>) {
          return value * value;
        } else if constexpr (std::is_same_v<Op, UnaryCube>) {
          return value * value * value;
        } else if constexpr (std::is_same_v<Op, UnaryReciprocal>) {
          return 1.0f / value;
        } else {
          return static_cast<float>(java_power(static_cast<double>(value), op.exponent));
        }
      },
      operation);
}

class UnarySampler final : public DensitySampler {
 public:
  UnarySampler(std::shared_ptr<const DensitySampler> input, UnaryOp operation)
      : input_(std::move(input)), operation_(std::move(operation)) {}

  [[nodiscard]] const UnaryOp& operation() const noexcept { return operation_; }
  [[nodiscard]] const std::shared_ptr<const DensitySampler>& input() const noexcept { return input_; }

  [[nodiscard]] ValueResult sample_value(SamplerContext& context, DensityPosition position) const override {
    auto value = input_->sample_value(context, position);
    if (value.error) return value;
    return {apply_unary(operation_, value.value, false), std::nullopt};
  }

  [[nodiscard]] VolumeResult sample_volume(SamplerContext& context, std::span<float> buffer,
                                           DensityVolume volume) const override {
    if (auto error = check_buffer(buffer, volume)) return error;
    if (auto error = input_->sample_volume(context, buffer, volume)) return error;
    for (float& value : buffer) value = apply_unary(operation_, value, true);
    return std::nullopt;
  }

 private:
  std::shared_ptr<const DensitySampler> input_;
  UnaryOp operation_;
};

[[nodiscard]] inline std::shared_ptr<const DensitySampler> compile_constant_exponent(
    std::shared_ptr<const DensitySampler> base, float exponent) {
  const float magnitude = std::abs(exponent);
  std::shared_ptr<const DensitySampler> positive;
  if (magnitude == 0.5f) {
    positive = std::make_shared<UnarySampler>(std::move(base), UnaryOp{UnarySqrt{}});
  } else if (magnitude == 1.0f) {
    positive = std::move(base);
  } else if (magnitude == 2.0f) {
    positive = std::make_shared<UnarySampler>(std::move(base), UnaryOp{UnarySquare{}});
  } else if (magnitude == 3.0f) {
    positive = std::make_shared<UnarySampler>(std::move(base), UnaryOp{UnaryCube{}});
  } else {
    // Other exponents keep the signed fallback; they are not negated into a reciprocal.
    return std::make_shared<UnarySampler>(std::move(base),
                                          UnaryOp{UnaryPowerExponent{static_cast<double>(exponent)}});
  }
  if (exponent < 0.0f) {
    return std::make_shared<UnarySampler>(std::move(positive), UnaryOp{UnaryReciprocal{}});
  }
  return positive;
}

// Both operands are evaluated in base/exponent order, even for zero and one bases.
class PowerSampler final : public DensitySampler {
 public:
  PowerSampler(std::shared_ptr<const DensitySampler> base,
               std::shared_ptr<const DensitySampler> exponent)
      : base_(std::move(base)), exponent_(std::move(exponent)) {}

  [[nodiscard]] ValueResult sample_value(SamplerContext& context, DensityPosition position) const override {
    auto base = base_->sample_value(context, position);
    if (base.error) return base;
    auto exponent = exponent_->sample_value(context, position);
    if (exponent.error) return exponent;
    return {static_cast<float>(java_power(static_cast<double>(base.value),
                                          static_cast<double>(exponent.value))),
            std::nullopt};
  }

  [[nodiscard]] VolumeResult sample_volume(SamplerContext& context, std::span<float> buffer,
                                           DensityVolume volume) const override {
    if (auto error = check_exact_buffer(buffer, volume)) return error;
    if (auto error = base_->sample_volume(context, buffer, volume)) return error;
    return context.with_buffer(volume.size(), [&](SamplerContext& ctx, std::span<float> scratch) -> VolumeResult {
      if (auto error = exponent_->sample_volume(ctx, scratch, volume)) return error;
      for (std::size_t i = 0; i < buffer.size(); ++i) {
        buffer[i] = static_cast<float>(java_power(static_cast<double>(buffer[i]),
                                                  static_cast<double>(scratch[i])));
      }
      return std::nullopt;
    });
  }

 private:
  std::shared_ptr<const DensitySampler> base_;
  std::shared_ptr<const DensitySampler> exponent_;
};

}  // namespace facile::core
