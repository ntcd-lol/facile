#pragma once

// Port of horizon-core/src/noise/stack.rs, with the minimal volume/error types
// and Noise interface it needs. Sampling coordinates are double; amplitudes
// and every noise result are float, as in the Rust source.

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

// Rust's unit error type: a noise range cannot contain NaN.
struct NanRange {};

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

// Rust Result<(), DensityError>: nullopt means Ok. Named distinctly from the
// other density ports' Result helpers, which use the same short name.
using NoiseDensityResult = std::optional<DensityError>;

namespace detail {

[[nodiscard]] inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] inline std::int32_t wrapping_mul_i32(std::int32_t a, std::int32_t b) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

} // namespace detail

// Bounded strided density volume, flat layout Z, X, Y (Y innermost).
// Java/Rust i32 wrapping is retained for coordinate arithmetic.
class DensityVolume {
public:
  DensityVolume(std::array<std::int32_t, 3> sizes, std::array<std::int32_t, 3> minimum,
                std::array<std::int32_t, 3> steps)
      : minimum_(minimum), steps_(steps) {
    for (std::int32_t v : sizes) {
      if (v <= 0) throw DensityError::NonpositiveDimensions;
    }
    for (std::int32_t v : steps) {
      if (v <= 0) throw DensityError::NonpositiveSteps;
    }
    constexpr std::size_t limit = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    std::size_t total = 1;
    for (std::size_t i = 0; i < 3; ++i) {
      const auto extent = static_cast<std::size_t>(sizes[i]);
      if (total > limit / extent) throw DensityError::VolumeTooLarge;
      total *= extent;
      sizes_[i] = extent;
    }
    size_ = total;
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const { return sizes_; }
  [[nodiscard]] std::size_t size() const { return size_; }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const {
    const auto offset = static_cast<std::int32_t>(static_cast<std::uint32_t>(index));
    return detail::wrapping_add_i32(minimum_[axis], detail::wrapping_mul_i32(offset, steps_[axis]));
  }

private:
  std::array<std::size_t, 3> sizes_{};
  std::array<std::int32_t, 3> minimum_{};
  std::array<std::int32_t, 3> steps_{};
  std::size_t size_ = 0;
};

class NoiseStackBuilder;

// Immutable noise sampler. Rust's Result<[f32; 2], NanRange> from range() is
// expressed by throwing NanRange; build() uses the same error channel.
class Noise {
public:
  virtual ~Noise() = default;

  [[nodiscard]] virtual std::array<float, 2> range() const = 0;
  [[nodiscard]] virtual float get2(double x, double z) const = 0;
  [[nodiscard]] virtual float get3(double x, double y, double z) const = 0;

  // Trait default: scalar Z/X/Y traversal with Y innermost.
  [[nodiscard]] virtual NoiseDensityResult add_to_volume(std::span<float> buffer, const DensityVolume& volume,
                                                    double xz_scale, double y_scale, float amplitude) const {
    if (buffer.size() < volume.size()) return DensityError::BufferTooShort;
    const auto sizes = volume.sizes();
    std::size_t index = 0;
    for (std::size_t z = 0; z < sizes[2]; ++z) {
      const double zz = static_cast<double>(volume.coordinate(2, z)) * xz_scale;
      for (std::size_t x = 0; x < sizes[0]; ++x) {
        const double xx = static_cast<double>(volume.coordinate(0, x)) * xz_scale;
        for (std::size_t y = 0; y < sizes[1]; ++y) {
          const double yy = static_cast<double>(volume.coordinate(1, y)) * y_scale;
          buffer[index] += amplitude * get3(xx, yy, zz);
          ++index;
        }
      }
    }
    return std::nullopt;
  }

  // Trait default ignores the mask and samples every Y.
  [[nodiscard]] virtual NoiseDensityResult add_to_needed(std::span<float> buffer, const DensityVolume& volume,
                                                    double xz_scale, double y_scale, float amplitude,
                                                    std::span<const std::uint64_t> /*needed*/) const {
    return add_to_volume(buffer, volume, xz_scale, y_scale, amplitude);
  }
};

struct NoiseLayer {
  // Arc<dyn Noise> becomes shared ownership of an immutable sampler.
  std::shared_ptr<const Noise> noise;
  double frequency = 1.0;
  float amplitude = 0.0f;
};

class NoiseStack final : public Noise {
public:
  [[nodiscard]] static NoiseStackBuilder builder();

  [[nodiscard]] const std::vector<NoiseLayer>& layers() const { return layers_; }

  // Rust Option<&Arc<dyn Noise>>: null when the index is out of range.
  [[nodiscard]] const std::shared_ptr<const Noise>* get_layer(std::size_t index) const {
    return index < layers_.size() ? &layers_[index].noise : nullptr;
  }

  [[nodiscard]] std::array<float, 2> range() const override { return range_; }

  [[nodiscard]] float get2(double x, double z) const override {
    float value = 0.0f;
    for (const NoiseLayer& layer : layers_) {
      value += layer.amplitude * layer.noise->get2(x * layer.frequency, z * layer.frequency);
    }
    return value;
  }

  [[nodiscard]] float get3(double x, double y, double z) const override {
    float value = 0.0f;
    for (const NoiseLayer& layer : layers_) {
      value += layer.amplitude
               * layer.noise->get3(x * layer.frequency, y * layer.frequency, z * layer.frequency);
    }
    return value;
  }

  [[nodiscard]] NoiseDensityResult add_to_volume(std::span<float> buffer, const DensityVolume& volume,
                                            double xz_scale, double y_scale, float amplitude) const override {
    return add_layers(buffer, volume, {xz_scale, y_scale}, amplitude, nullptr);
  }

  [[nodiscard]] NoiseDensityResult add_to_needed(std::span<float> buffer, const DensityVolume& volume,
                                            double xz_scale, double y_scale, float amplitude,
                                            std::span<const std::uint64_t> needed) const override {
    return add_layers(buffer, volume, {xz_scale, y_scale}, amplitude, &needed);
  }

private:
  friend class NoiseStackBuilder;

  [[nodiscard]] NoiseDensityResult add_layers(std::span<float> buffer, const DensityVolume& volume,
                                         std::array<double, 2> scales, float amplitude,
                                         const std::span<const std::uint64_t>* needed) const {
    if (buffer.size() < volume.size()) return DensityError::BufferTooShort;
    for (const NoiseLayer& layer : layers_) {
      const double layer_xz = scales[0] * layer.frequency;
      const double layer_y = scales[1] * layer.frequency;
      const float layer_amplitude = amplitude * layer.amplitude;
      const NoiseDensityResult error = needed
                                      ? layer.noise->add_to_needed(buffer, volume, layer_xz, layer_y,
                                                                   layer_amplitude, *needed)
                                      : layer.noise->add_to_volume(buffer, volume, layer_xz, layer_y,
                                                                   layer_amplitude);
      if (error) return error; // Rust's `?`
    }
    return std::nullopt;
  }

  std::vector<NoiseLayer> layers_;
  std::array<float, 2> range_{0.0f, 0.0f};
};

class NoiseStackBuilder {
public:
  NoiseStackBuilder& add(std::shared_ptr<const Noise> noise, double frequency, float amplitude) {
    layers_.push_back(NoiseLayer{std::move(noise), frequency, amplitude});
    return *this;
  }

  // Flattening rescales each existing layer before subsequent sampling.
  NoiseStackBuilder& add_stack(const NoiseStack& stack, double frequency, float amplitude) {
    for (const NoiseLayer& layer : stack.layers()) {
      layers_.push_back(NoiseLayer{layer.noise, layer.frequency * frequency,
                                   layer.amplitude * amplitude});
    }
    return *this;
  }

  [[nodiscard]] NoiseStack build() const {
    NoiseStack built;
    std::array<float, 2> range{0.0f, 0.0f};
    for (const NoiseLayer& layer : layers_) {
      const auto bounds = layer.noise->range(); // NanRange propagates as Rust's `?`
      if (std::isnan(layer.amplitude)) throw NanRange{};
      std::array<float, 2> scaled{};
      if (std::isnan(bounds[0]) || std::isnan(bounds[1])) {
        scaled = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
      } else {
        // Interval.mulBound defines zero times infinity as positive zero.
        const auto product = [amplitude = layer.amplitude](float v) {
          return (v == 0.0f || amplitude == 0.0f) ? 0.0f : v * amplitude;
        };
        const float a = product(bounds[0]);
        const float b = product(bounds[1]);
        if (a < b) {
          scaled = {a, b};
        } else if (a > b) {
          scaled = {b, a};
        } else if (a == 0.0f) {
          // Preserve signed zeros the way Rust's bit OR/AND combination does.
          const auto abits = std::bit_cast<std::uint32_t>(a);
          const auto bbits = std::bit_cast<std::uint32_t>(b);
          scaled = {std::bit_cast<float>(abits | bbits), std::bit_cast<float>(abits & bbits)};
        } else {
          scaled = {a, b};
        }
      }
      range = {range[0] + scaled[0], range[1] + scaled[1]};
      if (std::isnan(range[0]) || std::isnan(range[1])) {
        range = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
      }
      // Interval.of interns [0, 1], including a supplied negative zero.
      if (range[0] == 0.0f && range[1] == 1.0f) range[0] = 0.0f;
    }
    built.layers_ = layers_;
    built.range_ = range;
    return built;
  }

private:
  std::vector<NoiseLayer> layers_;
};

inline NoiseStackBuilder NoiseStack::builder() { return NoiseStackBuilder{}; }

} // namespace facile::core
