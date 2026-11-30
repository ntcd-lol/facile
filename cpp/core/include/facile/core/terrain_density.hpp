#pragma once

// Ports of horizon-core's density/terrain_noise.rs and density/surface.rs into a
// self-contained nested namespace. The other density ports each declare their
// own Result/Volume types in facile::core, so keeping this pair in
// facile::core::terrain lets world generation include it alongside the existing
// noise_perlin.hpp port without collisions.

#include "facile/core/noise_perlin.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace facile::core::terrain {

struct NanRange {};

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

enum class NoiseBuildError {
  PositiveLegacyOctaves,
  TooManyOctaves,
  NanRange,
};

enum class SampleError {
  BufferTooShort,
  NonpositiveSteps,
  SurfaceSearchOverflow,
  SurfaceRequiresSingleLayer,
};

using Range = std::variant<std::array<float, 2>, NanRange>;
using DensityErrorResult = std::optional<DensityError>;
using SampleErrorResult = std::optional<SampleError>;

template <class T> using ValueResult = std::variant<T, SampleError>;

[[nodiscard]] inline SampleError map_error(DensityError error) noexcept {
  switch (error) {
  case DensityError::NonpositiveDimensions:
    return SampleError::NonpositiveSteps;
  case DensityError::NonpositiveSteps:
    return SampleError::NonpositiveSteps;
  case DensityError::VolumeTooLarge:
    return SampleError::BufferTooShort;
  case DensityError::BufferTooShort:
    return SampleError::BufferTooShort;
  }
  return SampleError::BufferTooShort;
}

[[nodiscard]] inline DensityError map_density_error(::facile::core::DensityError error) noexcept {
  switch (error) {
  case ::facile::core::DensityError::NonpositiveDimensions:
    return DensityError::NonpositiveDimensions;
  case ::facile::core::DensityError::NonpositiveSteps:
    return DensityError::NonpositiveSteps;
  case ::facile::core::DensityError::VolumeTooLarge:
    return DensityError::VolumeTooLarge;
  case ::facile::core::DensityError::BufferTooShort:
    return DensityError::BufferTooShort;
  }
  return DensityError::BufferTooShort;
}

namespace detail {

[[nodiscard]] inline std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] inline std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

// Rust's saturating `f64 as i32`, with NaN mapped to zero.
[[nodiscard]] inline std::int32_t floor_i32(double value) noexcept {
  constexpr std::int32_t kMin = std::numeric_limits<std::int32_t>::min();
  constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
  if (std::isnan(value))
    return 0;
  if (value >= static_cast<double>(kMax))
    return kMax;
  if (value <= static_cast<double>(kMin))
    return kMin;
  const auto truncated = static_cast<std::int32_t>(value);
  if (value < static_cast<double>(truncated))
    return truncated == kMin ? kMin : truncated - 1;
  return truncated;
}

} // namespace detail

// Bounded strided volume with Java/Rust wrapping coordinate arithmetic. The
// flat layout matches the Rust density module: Z outer, X middle, Y inner.
class Volume {
public:
  using Coordinates = std::array<std::int32_t, 3>;
  using Sizes = std::array<std::int32_t, 3>;
  using CreateResult = std::variant<Volume, DensityError>;

  [[nodiscard]] static CreateResult create(Sizes sizes, Coordinates minimum,
                                           Coordinates steps) noexcept {
    for (std::int32_t value : sizes) {
      if (value <= 0)
        return DensityError::NonpositiveDimensions;
    }
    for (std::int32_t value : steps) {
      if (value <= 0)
        return DensityError::NonpositiveSteps;
    }
    std::array<std::size_t, 3> extents{};
    std::size_t total = 1;
    constexpr std::size_t limit =
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    for (std::size_t i = 0; i < 3; ++i) {
      extents[i] = static_cast<std::size_t>(sizes[i]);
      if (total > limit / extents[i])
        return DensityError::VolumeTooLarge;
      total *= extents[i];
    }
    return Volume(extents, minimum, steps, total);
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const noexcept { return sizes_; }
  [[nodiscard]] Coordinates minimum() const noexcept { return minimum_; }
  [[nodiscard]] Coordinates steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const noexcept {
    const auto offset = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(index));
    return detail::wrapping_add(minimum_[axis], detail::wrapping_mul(offset, steps_[axis]));
  }

private:
  Volume(std::array<std::size_t, 3> sizes, Coordinates minimum, Coordinates steps,
         std::size_t size) noexcept
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  std::array<std::size_t, 3> sizes_{};
  Coordinates minimum_{};
  Coordinates steps_{};
  std::size_t size_ = 0;
};

[[nodiscard]] inline DensityErrorResult check_buffer(std::span<const float> buffer,
                                                     const Volume& volume) noexcept {
  if (buffer.size() < volume.size())
    return DensityError::BufferTooShort;
  return std::nullopt;
}

template <class F> [[nodiscard]] SampleErrorResult visit(const Volume& volume, F&& cell) {
  const auto sizes = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sizes[2]; ++z) {
    for (std::size_t x = 0; x < sizes[0]; ++x) {
      for (std::size_t y = 0; y < sizes[1]; ++y) {
        const auto error =
            cell(index++, Volume::Coordinates{volume.coordinate(0, x), volume.coordinate(1, y),
                                              volume.coordinate(2, z)});
        if (error)
          return error;
      }
    }
  }
  return std::nullopt;
}

template <class F> [[nodiscard]] DensityErrorResult visit_density(const Volume& volume, F&& cell) {
  const auto sizes = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sizes[2]; ++z) {
    for (std::size_t x = 0; x < sizes[0]; ++x) {
      for (std::size_t y = 0; y < sizes[1]; ++y) {
        const auto error =
            cell(index++, Volume::Coordinates{volume.coordinate(0, x), volume.coordinate(1, y),
                                              volume.coordinate(2, z)});
        if (error)
          return error;
      }
    }
  }
  return std::nullopt;
}

// Minimal immutable noise interface used by the blended-noise port.
class Noise {
public:
  virtual ~Noise() = default;

  [[nodiscard]] virtual Range range() const = 0;
  [[nodiscard]] virtual float get2(double x, double z) const = 0;
  [[nodiscard]] virtual float get3(double x, double y, double z) const = 0;

  [[nodiscard]] virtual DensityErrorResult add_to_volume(std::span<float> buffer,
                                                         const Volume& volume, double xz_scale,
                                                         double y_scale, float amplitude) const {
    if (const auto error = check_buffer(buffer, volume))
      return error;
    return visit_density(volume, [&](std::size_t index, const Volume::Coordinates& p) {
      buffer[index] += amplitude * get3(static_cast<double>(p[0]) * xz_scale,
                                        static_cast<double>(p[1]) * y_scale,
                                        static_cast<double>(p[2]) * xz_scale);
      return DensityErrorResult{};
    });
  }

  [[nodiscard]] virtual DensityErrorResult
  add_to_needed(std::span<float> buffer, const Volume& volume, double xz_scale, double y_scale,
                float amplitude, std::span<const std::uint64_t> /*needed*/) const {
    return add_to_volume(buffer, volume, xz_scale, y_scale, amplitude);
  }
};

using NoisePtr = std::shared_ptr<const Noise>;

// Adapts the already-ported SmearedPerlinNoise to the terrain Noise interface.
class SmearedNoise final : public Noise {
public:
  template <class RandomSource>
  [[nodiscard]] static SmearedNoise create(RandomSource& random, double fudge_y_scale) {
    return SmearedNoise(::facile::core::SmearedPerlinNoise::create(random, fudge_y_scale));
  }

  explicit SmearedNoise(::facile::core::SmearedPerlinNoise inner) : inner_(std::move(inner)) {}

  [[nodiscard]] Range range() const override {
    const auto result = inner_.range();
    if (std::holds_alternative<::facile::core::NanRange>(result))
      return NanRange{};
    return std::get<std::array<float, 2>>(result);
  }

  [[nodiscard]] float get2(double x, double z) const override { return inner_.get2(x, z); }
  [[nodiscard]] float get3(double x, double y, double z) const override {
    return inner_.get3(x, y, z);
  }

  [[nodiscard]] DensityErrorResult add_to_volume(std::span<float> buffer, const Volume& volume,
                                                 double xz_scale, double y_scale,
                                                 float amplitude) const override {
    const auto sizes = volume.sizes();
    const auto outer = ::facile::core::DensityVolume::create({static_cast<std::int32_t>(sizes[0]),
                                                              static_cast<std::int32_t>(sizes[1]),
                                                              static_cast<std::int32_t>(sizes[2])},
                                                             volume.minimum(), volume.steps());
    if (std::holds_alternative<::facile::core::DensityError>(outer)) {
      return map_density_error(std::get<::facile::core::DensityError>(outer));
    }
    const auto error = inner_.add_to_volume(buffer, std::get<::facile::core::DensityVolume>(outer),
                                            xz_scale, y_scale, amplitude);
    if (!error)
      return std::nullopt;
    return map_density_error(*error);
  }

  [[nodiscard]] DensityErrorResult
  add_to_needed(std::span<float> buffer, const Volume& volume, double xz_scale, double y_scale,
                float amplitude, std::span<const std::uint64_t> needed) const override {
    const auto sizes = volume.sizes();
    const auto outer = ::facile::core::DensityVolume::create({static_cast<std::int32_t>(sizes[0]),
                                                              static_cast<std::int32_t>(sizes[1]),
                                                              static_cast<std::int32_t>(sizes[2])},
                                                             volume.minimum(), volume.steps());
    if (std::holds_alternative<::facile::core::DensityError>(outer)) {
      return map_density_error(std::get<::facile::core::DensityError>(outer));
    }
    const auto error = inner_.add_to_needed(buffer, std::get<::facile::core::DensityVolume>(outer),
                                            xz_scale, y_scale, amplitude, needed);
    if (!error)
      return std::nullopt;
    return map_density_error(*error);
  }

private:
  ::facile::core::SmearedPerlinNoise inner_;
};

struct NoiseLayer {
  NoisePtr noise;
  double frequency = 1.0;
  float amplitude = 0.0F;
};

class NoiseStack;

class NoiseStackBuilder {
public:
  NoiseStackBuilder& add(NoisePtr noise, double frequency, float amplitude) {
    layers_.push_back(NoiseLayer{std::move(noise), frequency, amplitude});
    return *this;
  }

  NoiseStackBuilder& add_stack(const NoiseStack& stack, double frequency, float amplitude);

  [[nodiscard]] NoiseStack build() const;

private:
  std::vector<NoiseLayer> layers_;
};

// noise/stack.rs: immutable octave stack with Rust's interval arithmetic.
class NoiseStack final : public Noise {
public:
  [[nodiscard]] static NoiseStackBuilder builder() { return NoiseStackBuilder{}; }

  [[nodiscard]] const std::vector<NoiseLayer>& layers() const noexcept { return layers_; }
  [[nodiscard]] const NoiseLayer* get_layer(std::size_t index) const noexcept {
    return index < layers_.size() ? &layers_[index] : nullptr;
  }

  [[nodiscard]] Range range() const override { return range_; }

  [[nodiscard]] float get2(double x, double z) const override {
    float value = 0.0F;
    for (const NoiseLayer& layer : layers_) {
      value += layer.amplitude * layer.noise->get2(x * layer.frequency, z * layer.frequency);
    }
    return value;
  }

  [[nodiscard]] float get3(double x, double y, double z) const override {
    float value = 0.0F;
    for (const NoiseLayer& layer : layers_) {
      value += layer.amplitude *
               layer.noise->get3(x * layer.frequency, y * layer.frequency, z * layer.frequency);
    }
    return value;
  }

  [[nodiscard]] DensityErrorResult add_to_volume(std::span<float> buffer, const Volume& volume,
                                                 double xz_scale, double y_scale,
                                                 float amplitude) const override {
    return add_layers(buffer, volume, xz_scale, y_scale, amplitude, nullptr);
  }

  [[nodiscard]] DensityErrorResult
  add_to_needed(std::span<float> buffer, const Volume& volume, double xz_scale, double y_scale,
                float amplitude, std::span<const std::uint64_t> needed) const override {
    return add_layers(buffer, volume, xz_scale, y_scale, amplitude, &needed);
  }

private:
  friend class NoiseStackBuilder;

  [[nodiscard]] DensityErrorResult add_layers(std::span<float> buffer, const Volume& volume,
                                              double xz_scale, double y_scale, float amplitude,
                                              const std::span<const std::uint64_t>* needed) const {
    if (const auto error = check_buffer(buffer, volume))
      return error;
    for (const NoiseLayer& layer : layers_) {
      const double layer_xz = xz_scale * layer.frequency;
      const double layer_y = y_scale * layer.frequency;
      const float layer_amplitude = amplitude * layer.amplitude;
      const DensityErrorResult error =
          needed ? layer.noise->add_to_needed(buffer, volume, layer_xz, layer_y, layer_amplitude,
                                              *needed)
                 : layer.noise->add_to_volume(buffer, volume, layer_xz, layer_y, layer_amplitude);
      if (error)
        return error;
    }
    return std::nullopt;
  }

  std::vector<NoiseLayer> layers_;
  Range range_{std::array<float, 2>{0.0F, 0.0F}};
};

inline NoiseStackBuilder& NoiseStackBuilder::add_stack(const NoiseStack& stack, double frequency,
                                                       float amplitude) {
  for (const NoiseLayer& layer : stack.layers()) {
    layers_.push_back(
        NoiseLayer{layer.noise, layer.frequency * frequency, layer.amplitude * amplitude});
  }
  return *this;
}

inline NoiseStack NoiseStackBuilder::build() const {
  NoiseStack built;
  std::array<float, 2> range{0.0F, 0.0F};
  for (const NoiseLayer& layer : layers_) {
    const Range bounds = layer.noise->range();
    if (std::holds_alternative<NanRange>(bounds))
      throw NanRange{};
    const auto values = std::get<std::array<float, 2>>(bounds);
    if (std::isnan(layer.amplitude))
      throw NanRange{};
    std::array<float, 2> scaled{};
    if (std::isnan(values[0]) || std::isnan(values[1])) {
      scaled = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
    } else {
      const auto product = [amplitude = layer.amplitude](float v) {
        return (v == 0.0F || amplitude == 0.0F) ? 0.0F : v * amplitude;
      };
      const float a = product(values[0]);
      const float b = product(values[1]);
      if (a < b) {
        scaled = {a, b};
      } else if (a > b) {
        scaled = {b, a};
      } else if (a == 0.0F) {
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
    if (range[0] == 0.0F && range[1] == 1.0F)
      range[0] = 0.0F;
  }
  built.layers_ = layers_;
  built.range_ = range;
  return built;
}

// density/terrain_noise.rs: vanilla's old blended terrain FBM construction.
template <class RandomSource>
[[nodiscard]] std::variant<NoiseStack, NoiseBuildError>
create_blended_fbm(RandomSource& random, std::int32_t first_octave, double smear,
                   double amplitude) {
  if (first_octave > 0)
    return NoiseBuildError::PositiveLegacyOctaves;
  if (first_octave < -4095)
    return NoiseBuildError::TooManyOctaves;

  const std::int32_t count = 1 - first_octave;
  const double power =
      count > 1023 ? std::numeric_limits<double>::infinity()
                   : std::bit_cast<double>((static_cast<std::uint64_t>(count + 1023) << 52));
  double layer_amplitude = amplitude / (power - 1.0);
  double frequency = 1.0;
  auto builder = NoiseStack::builder();
  for (std::int32_t i = 0; i < count; ++i) {
    builder.add(std::make_shared<SmearedNoise>(SmearedNoise::create(random, smear * frequency)),
                frequency, static_cast<float>(layer_amplitude));
    frequency /= 2.0;
    layer_amplitude *= 2.0;
  }
  try {
    return builder.build();
  } catch (const NanRange&) {
    return NoiseBuildError::NanRange;
  }
}

struct BlendedFbmSet {
  NoiseStack min_limit;
  NoiseStack max_limit;
  NoiseStack main;
};

struct BlendedNoise {
  double xz_scale = 0.0;
  double y_scale = 0.0;
  double xz_factor = 1.0;
  double y_factor = 1.0;
  double smear_scale_multiplier = 1.0;

  template <class RandomSource>
  [[nodiscard]] std::variant<BlendedFbmSet, NoiseBuildError>
  create_fbm_set(RandomSource& random) const {
    const double smear = (684.412 * y_scale) * smear_scale_multiplier;
    const double main_smear = smear / y_factor;
    const auto min_result = create_blended_fbm(random, -15, smear, 0.9999847412109375);
    if (std::holds_alternative<NoiseBuildError>(min_result)) {
      return std::get<NoiseBuildError>(min_result);
    }
    const auto max_result = create_blended_fbm(random, -15, smear, 0.9999847412109375);
    if (std::holds_alternative<NoiseBuildError>(max_result)) {
      return std::get<NoiseBuildError>(max_result);
    }
    const auto main_result = create_blended_fbm(random, -7, main_smear, 12.75);
    if (std::holds_alternative<NoiseBuildError>(main_result)) {
      return std::get<NoiseBuildError>(main_result);
    }
    return BlendedFbmSet{std::get<NoiseStack>(min_result), std::get<NoiseStack>(max_result),
                         std::get<NoiseStack>(main_result)};
  }

  template <class RandomSource>
  [[nodiscard]] std::variant<std::shared_ptr<const class Sampler>, NoiseBuildError>
  compile(RandomSource& random) const;

  [[nodiscard]] std::variant<std::array<float, 2>, NoiseBuildError> range() const {
    const double smear = (684.412 * y_scale) * smear_scale_multiplier;
    float minimum = 0.0F;
    float maximum = 0.0F;
    double frequency = 1.0;
    double amplitude = 0.9999847412109375 / 65535.0;
    for (int i = 0; i < 16; ++i) {
      const float bound = static_cast<float>(std::abs(smear * frequency) + 2.0);
      const float scaled = static_cast<float>(amplitude);
      minimum += -bound * scaled;
      maximum += bound * scaled;
      frequency /= 2.0;
      amplitude *= 2.0;
    }
    return std::array<float, 2>{minimum, maximum};
  }
};

struct SamplerContext {};

class Sampler {
public:
  using Value = ValueResult<float>;
  using Void = SampleErrorResult;

  virtual ~Sampler() = default;

  [[nodiscard]] virtual Value sample_value(SamplerContext& context,
                                           Volume::Coordinates position) const = 0;

  [[nodiscard]] virtual Void sample_volume(SamplerContext& context, std::span<float> output,
                                           const Volume& volume) const {
    if (output.size() < volume.size())
      return SampleError::BufferTooShort;
    return visit(volume, [&](std::size_t index, const Volume::Coordinates& position) {
      const Value value = sample_value(context, position);
      if (std::holds_alternative<SampleError>(value))
        return Void(std::get<SampleError>(value));
      output[index] = std::get<float>(value);
      return Void{};
    });
  }
};

using SamplerPtr = std::shared_ptr<const Sampler>;

[[nodiscard]] inline float value_of(const Sampler::Value& value) { return std::get<float>(value); }

class ConstantSampler final : public Sampler {
public:
  explicit ConstantSampler(float value) : value_(value) {}
  [[nodiscard]] Value sample_value(SamplerContext&, Volume::Coordinates) const override {
    return value_;
  }

private:
  float value_;
};

class NoiseSampler final : public Sampler {
public:
  NoiseSampler(NoisePtr noise, double xz_scale, double y_scale)
      : noise_(std::move(noise)), xz_scale_(xz_scale), y_scale_(y_scale) {}

  [[nodiscard]] Value sample_value(SamplerContext&, Volume::Coordinates p) const override {
    return noise_->get3(static_cast<double>(p[0]) * xz_scale_, static_cast<double>(p[1]) * y_scale_,
                        static_cast<double>(p[2]) * xz_scale_);
  }

  [[nodiscard]] Void sample_volume(SamplerContext&, std::span<float> output,
                                   const Volume& volume) const override {
    const auto error = check_buffer(output, volume);
    if (error)
      return map_error(*error);
    std::fill(output.begin(), output.begin() + volume.size(), 0.0F);
    const auto density_error = noise_->add_to_volume(output, volume, xz_scale_, y_scale_, 1.0F);
    if (!density_error)
      return std::nullopt;
    return map_error(*density_error);
  }

private:
  NoisePtr noise_;
  double xz_scale_;
  double y_scale_;
};

class UnarySampler final : public Sampler {
public:
  enum class Operation { Add, Multiply, Clamp };

  UnarySampler(SamplerPtr input, Operation operation, float value, float minimum, float maximum)
      : input_(std::move(input)), operation_(operation), value_(value), minimum_(minimum),
        maximum_(maximum) {}

  [[nodiscard]] static SamplerPtr add(SamplerPtr input, float value) {
    return std::make_shared<UnarySampler>(std::move(input), Operation::Add, value, 0.0F, 0.0F);
  }

  [[nodiscard]] static SamplerPtr multiply(SamplerPtr input, float value) {
    return std::make_shared<UnarySampler>(std::move(input), Operation::Multiply, value, 0.0F, 0.0F);
  }

  [[nodiscard]] static SamplerPtr clamp(SamplerPtr input, float minimum, float maximum) {
    return std::make_shared<UnarySampler>(std::move(input), Operation::Clamp, 0.0F, minimum,
                                          maximum);
  }

  [[nodiscard]] Value sample_value(SamplerContext& context, Volume::Coordinates p) const override {
    const Value input = input_->sample_value(context, p);
    if (std::holds_alternative<SampleError>(input))
      return std::get<SampleError>(input);
    const float x = std::get<float>(input);
    switch (operation_) {
    case Operation::Add:
      return x + value_;
    case Operation::Multiply:
      return x * value_;
    case Operation::Clamp:
      return std::clamp(x, minimum_, maximum_);
    }
    return x;
  }

private:
  SamplerPtr input_;
  Operation operation_;
  float value_;
  float minimum_;
  float maximum_;
};

class LerpSampler final : public Sampler {
public:
  LerpSampler(SamplerPtr alpha, SamplerPtr first, SamplerPtr second)
      : alpha_(std::move(alpha)), first_(std::move(first)), second_(std::move(second)) {}

  [[nodiscard]] Value sample_value(SamplerContext& context, Volume::Coordinates p) const override {
    const Value alpha = alpha_->sample_value(context, p);
    if (std::holds_alternative<SampleError>(alpha))
      return std::get<SampleError>(alpha);
    const Value first = first_->sample_value(context, p);
    if (std::holds_alternative<SampleError>(first))
      return std::get<SampleError>(first);
    const Value second = second_->sample_value(context, p);
    if (std::holds_alternative<SampleError>(second))
      return std::get<SampleError>(second);
    const float a = std::get<float>(alpha);
    const float start = std::get<float>(first);
    const float end = std::get<float>(second);
    return start + a * (end - start);
  }

private:
  SamplerPtr alpha_;
  SamplerPtr first_;
  SamplerPtr second_;
};

template <class RandomSource>
std::variant<SamplerPtr, NoiseBuildError> BlendedNoise::compile(RandomSource& random) const {
  const auto set_result = create_fbm_set(random);
  if (std::holds_alternative<NoiseBuildError>(set_result)) {
    return std::get<NoiseBuildError>(set_result);
  }
  const auto& layers = std::get<BlendedFbmSet>(set_result);
  const double xz = 684.412 * xz_scale;
  const double y = 684.412 * y_scale;
  SamplerPtr min_limit =
      std::make_shared<NoiseSampler>(std::make_shared<NoiseStack>(layers.min_limit), xz, y);
  SamplerPtr max_limit =
      std::make_shared<NoiseSampler>(std::make_shared<NoiseStack>(layers.max_limit), xz, y);
  SamplerPtr main = std::make_shared<NoiseSampler>(std::make_shared<NoiseStack>(layers.main),
                                                   xz / xz_factor, y / y_factor);
  SamplerPtr alpha = UnarySampler::clamp(UnarySampler::add(std::move(main), 0.5F), 0.0F, 1.0F);
  return std::static_pointer_cast<const Sampler>(
      std::make_shared<LerpSampler>(std::move(alpha), std::move(min_limit), std::move(max_limit)));
}

// density/surface.rs: descending cell-boundary surface search.
class FindTopSurfaceSampler final : public Sampler {
public:
  using CreateResult = std::variant<FindTopSurfaceSampler, SampleError>;

  [[nodiscard]] static CreateResult create(SamplerPtr density, SamplerPtr upper_bound,
                                           std::int32_t lower_bound, std::int32_t cell_height) {
    if (cell_height <= 0)
      return SampleError::NonpositiveSteps;
    return FindTopSurfaceSampler(std::move(density), std::move(upper_bound), lower_bound,
                                 cell_height);
  }

  [[nodiscard]] Value sample_value(SamplerContext& context, Volume::Coordinates p) const override {
    const Value upper = upper_bound_->sample_value(context, p);
    if (std::holds_alternative<SampleError>(upper))
      return std::get<SampleError>(upper);
    const auto surface = find_surface_from(context, p[0], p[2], std::get<float>(upper));
    if (std::holds_alternative<SampleError>(surface))
      return std::get<SampleError>(surface);
    return static_cast<float>(std::get<std::int32_t>(surface));
  }

  [[nodiscard]] Void sample_volume(SamplerContext& context, std::span<float> output,
                                   const Volume& volume) const override {
    if (output.size() < volume.size())
      return SampleError::BufferTooShort;
    if (volume.sizes()[1] != 1)
      return SampleError::SurfaceRequiresSingleLayer;
    const Void upper_error = upper_bound_->sample_volume(context, output, volume);
    if (upper_error)
      return upper_error;
    return visit(volume, [&](std::size_t index, const Volume::Coordinates& p) {
      const auto surface = find_surface_from(context, p[0], p[2], output[index]);
      if (std::holds_alternative<SampleError>(surface))
        return Void(std::get<SampleError>(surface));
      output[index] = static_cast<float>(std::get<std::int32_t>(surface));
      return Void{};
    });
  }

private:
  FindTopSurfaceSampler(SamplerPtr density, SamplerPtr upper_bound, std::int32_t lower_bound,
                        std::int32_t cell_height)
      : density_(std::move(density)), upper_bound_(std::move(upper_bound)),
        lower_bound_(lower_bound), cell_height_(cell_height) {}

  [[nodiscard]] std::variant<std::int32_t, SampleError>
  find_surface_from(SamplerContext& context, std::int32_t x, std::int32_t z, float upper) const {
    const float quotient = upper / static_cast<float>(cell_height_);
    const std::int32_t floor = detail::floor_i32(static_cast<double>(quotient));
    std::int32_t y = detail::wrapping_mul(floor, cell_height_);
    if (y <= lower_bound_)
      return lower_bound_;
    while (y >= lower_bound_) {
      const Value density = density_->sample_value(context, Volume::Coordinates{x, y, z});
      if (std::holds_alternative<SampleError>(density))
        return std::get<SampleError>(density);
      if (std::get<float>(density) > 0.0F)
        return y;
      if (y < std::numeric_limits<std::int32_t>::min() + cell_height_) {
        return SampleError::SurfaceSearchOverflow;
      }
      y -= cell_height_;
    }
    return lower_bound_;
  }

  SamplerPtr density_;
  SamplerPtr upper_bound_;
  std::int32_t lower_bound_;
  std::int32_t cell_height_;
};

// Mirrors Rust's SliceSampler with Y fixed to zero (SliceAxes::Y(0)).
class SliceSampler final : public Sampler {
public:
  explicit SliceSampler(SamplerPtr input, std::int32_t fixed_y = 0)
      : input_(std::move(input)), fixed_y_(fixed_y) {}

  [[nodiscard]] Value sample_value(SamplerContext& context, Volume::Coordinates p) const override {
    p[1] = fixed_y_;
    return input_->sample_value(context, p);
  }

private:
  SamplerPtr input_;
  std::int32_t fixed_y_;
};

[[nodiscard]] inline std::variant<SamplerPtr, SampleError>
compile_surface_search(SamplerPtr density, SamplerPtr upper_bound, std::int32_t lower_bound,
                       std::int32_t cell_height) {
  const auto search = FindTopSurfaceSampler::create(std::move(density), std::move(upper_bound),
                                                    lower_bound, cell_height);
  if (std::holds_alternative<SampleError>(search))
    return std::get<SampleError>(search);
  return std::static_pointer_cast<const Sampler>(std::make_shared<SliceSampler>(
      std::make_shared<FindTopSurfaceSampler>(std::get<FindTopSurfaceSampler>(search))));
}

} // namespace facile::core::terrain
