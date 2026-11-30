#pragma once

// Port of crates/horizon-core/src/noise/normal.rs (the normal-noise builder and
// its modern/legacy stack creators). The Perlin sampler and noise stack it
// needs live in normal_detail so they cannot collide with a later port of
// noise/perlin.rs or noise/stack.rs.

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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "facile/core/random.hpp"

namespace facile::core {

enum class NoiseBuildError : std::uint8_t {
  NegativeOctaveCount,
  TooManyOctaves,
  CountAfterModifiers,
  ModifierIndex,
  EmptyAmplitudes,
  NanRange,
  InvertedRange,
  MissingNoiseLevels,
  PositiveLegacyOctaves,
  LegacyWorkLimit,
};

[[nodiscard]] constexpr std::string_view noise_build_error_message(NoiseBuildError error) noexcept {
  switch (error) {
  case NoiseBuildError::NegativeOctaveCount: return "octave count cannot be negative";
  case NoiseBuildError::TooManyOctaves: return "octave count exceeds the 4096-layer allocation bound";
  case NoiseBuildError::CountAfterModifiers: return "cannot change octave count after setting amplitude modifiers";
  case NoiseBuildError::ModifierIndex: return "amplitude modifier index is outside the octave range";
  case NoiseBuildError::EmptyAmplitudes: return "at least one amplitude is required";
  case NoiseBuildError::NanRange: return "noise interval bounds cannot include NaN";
  case NoiseBuildError::InvertedRange: return "noise interval lower bound exceeds its upper bound";
  case NoiseBuildError::MissingNoiseLevels: return "legacy initializer could not create all nonzero octaves";
  case NoiseBuildError::PositiveLegacyOctaves: return "positive legacy octaves are disabled";
  case NoiseBuildError::LegacyWorkLimit: return "legacy initializer exceeds the 4096-octave work bound";
  }
  return {};
}

enum class Normalization : std::uint8_t { Enabled, Disabled, Legacy };

struct OctaveInfo {
  std::int32_t octave_index = 0;
  double frequency = 0.0;
  double amplitude = 0.0;

  [[nodiscard]] std::string seed() const { return "octave_" + std::to_string(octave_index); }
};

namespace normal_detail {

inline constexpr std::int32_t kMaxBuilderOctaves = 4096;
inline constexpr double kSecondFrequency = 1.0181268882175227;
inline constexpr double kNoiseDeviation = 0.2702247831245211;

// Rust's wrapping i32 arithmetic.
[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_neg(std::int32_t a) noexcept { return wrapping_sub(0, a); }

// Rust's `f64 as i32` saturates (NaN becomes zero); the C++ cast does not.
[[nodiscard]] inline std::int32_t floor_i32(double value) noexcept {
  constexpr auto kMin = std::numeric_limits<std::int32_t>::min();
  constexpr auto kMax = std::numeric_limits<std::int32_t>::max();
  if (std::isnan(value)) return 0;
  if (value >= static_cast<double>(kMax)) return kMax;
  if (value <= static_cast<double>(kMin)) return kMin;
  const auto truncated = static_cast<std::int32_t>(value);
  return value < static_cast<double>(truncated) ? (truncated == kMin ? kMin : truncated - 1) : truncated;
}

// Math.pow(2, integer) with exact subnormals and saturation, not std::pow.
[[nodiscard]] inline double power_of_two(std::int32_t exponent) noexcept {
  if (exponent <= -1075) return 0.0;
  if (exponent <= -1023) return std::bit_cast<double>(1ULL << (exponent + 1074));
  if (exponent <= 1023) {
    return std::bit_cast<double>(static_cast<std::uint64_t>(exponent + 1023) << 52);
  }
  return std::numeric_limits<double>::infinity();
}

[[nodiscard]] inline double wrap(double value) noexcept {
  const double half = std::bit_cast<double>(std::bit_cast<std::uint64_t>(16777216.0) - 1ULL);
  if (value >= -half && value < half) return value;
  return value - std::floor(value / 33554432.0 + 0.5) * 33554432.0;
}

// A positional fork of LegacyRandom, with Java's wrapping 31-fold string hash.
// Octave names are ASCII, so their UTF-8 bytes equal their UTF-16 units.
struct PositionalFork {
  std::uint64_t base = 0;

  [[nodiscard]] LegacyRandom from_hash_of(std::string_view name) const noexcept {
    std::uint32_t hash = 0;
    for (unsigned char c : name) hash = hash * 31U + static_cast<std::uint32_t>(c);
    const auto signed_hash = std::bit_cast<std::int32_t>(hash);
    const auto mixed = static_cast<std::uint64_t>(static_cast<std::int64_t>(signed_hash)) & LegacyRandom::kMask;
    return LegacyRandom::from_state(mixed ^ base);
  }
};

[[nodiscard]] inline PositionalFork fork_positional_random(LegacyRandom& random) {
  const auto seed = random.next_long();
  return {(static_cast<std::uint64_t>(seed) ^ LegacyRandom::kMultiplier) & LegacyRandom::kMask};
}

struct GradientTable {
  std::array<double, 3> offsets{};
  std::array<std::uint8_t, 256> permutations{};

  [[nodiscard]] static GradientTable create(LegacyRandom& random, double offset_scale) {
    GradientTable table;
    // A zero scale still consumes all three draws.
    for (auto& offset : table.offsets) offset = random.next_double() * offset_scale;
    for (std::size_t i = 0; i < table.permutations.size(); ++i) {
      table.permutations[i] = static_cast<std::uint8_t>(i);
    }
    for (std::size_t i = 0; i < table.permutations.size(); ++i) {
      const auto draw = random.next_int_bound(static_cast<std::int32_t>(table.permutations.size() - i));
      const auto other = i + static_cast<std::size_t>(draw);
      std::swap(table.permutations[i], table.permutations[other]);
    }
    return table;
  }

  [[nodiscard]] std::int32_t permute(std::int32_t index) const noexcept {
    return static_cast<std::int32_t>(permutations[static_cast<std::size_t>(index & 255)]);
  }
};

// The 16 Perlin directions (the last four repeat earlier ones).
inline constexpr std::array<std::array<float, 3>, 16> kPerlinGradients{{
    {1.0f, 1.0f, 0.0f},   {-1.0f, 1.0f, 0.0f},  {1.0f, -1.0f, 0.0f},  {-1.0f, -1.0f, 0.0f},
    {1.0f, 0.0f, 1.0f},   {-1.0f, 0.0f, 1.0f},  {1.0f, 0.0f, -1.0f},  {-1.0f, 0.0f, -1.0f},
    {0.0f, 1.0f, 1.0f},   {0.0f, -1.0f, 1.0f},  {0.0f, 1.0f, -1.0f},  {0.0f, -1.0f, -1.0f},
    {1.0f, 1.0f, 0.0f},   {0.0f, -1.0f, 1.0f},  {-1.0f, 1.0f, 0.0f},  {0.0f, -1.0f, -1.0f},
}};

[[nodiscard]] inline float dot(std::array<float, 3> gradient, std::array<float, 3> point) noexcept {
  return gradient[0] * point[0] + gradient[1] * point[1] + gradient[2] * point[2];
}
[[nodiscard]] inline float smoothstep(float value) noexcept {
  return value * value * value * (value * (value * 6.0f - 15.0f) + 10.0f);
}
[[nodiscard]] inline float lerp(float delta, float start, float end) noexcept {
  return start + delta * (end - start);
}
[[nodiscard]] inline float lerp2(float a, float b, std::array<float, 4> values) noexcept {
  return lerp(b, lerp(a, values[0], values[1]), lerp(a, values[2], values[3]));
}
[[nodiscard]] inline float lerp3(std::array<float, 3> fade, std::array<float, 8> values) noexcept {
  return lerp(fade[2],
              lerp2(fade[0], fade[1], {values[0], values[1], values[2], values[3]}),
              lerp2(fade[0], fade[1], {values[4], values[5], values[6], values[7]}));
}

class Noise {
public:
  virtual ~Noise() = default;
  [[nodiscard]] virtual std::array<float, 2> range() const noexcept = 0;
  [[nodiscard]] virtual float get2(double x, double z) const noexcept = 0;
  [[nodiscard]] virtual float get3(double x, double y, double z) const noexcept = 0;
};

class PerlinNoise final : public Noise {
public:
  explicit PerlinNoise(LegacyRandom& random) : table_(GradientTable::create(random, 256.0)) {}

  [[nodiscard]] std::array<float, 2> range() const noexcept override { return {-2.0f, 2.0f}; }
  [[nodiscard]] float get2(double x, double z) const noexcept override {
    return get3(wrap(x), 0.0, wrap(z));
  }
  [[nodiscard]] float get3(double x, double y, double z) const noexcept override {
    const std::array<double, 3> input{x, y, z};
    std::array<std::int32_t, 3> cell{};
    std::array<double, 3> relative{};
    for (std::size_t i = 0; i < 3; ++i) {
      const double shifted = wrap(input[i]) + table_.offsets[i];
      cell[i] = floor_i32(shifted);
      relative[i] = shifted - static_cast<double>(cell[i]);
    }
    const std::array<float, 3> point{static_cast<float>(relative[0]), static_cast<float>(relative[1]),
                                     static_cast<float>(relative[2])};
    return sample(cell, point, point[1]);
  }

private:
  [[nodiscard]] std::array<std::int32_t, 8> gradient_indices_at(std::int32_t p, std::int32_t q,
                                                                std::int32_t cell_y,
                                                                std::int32_t cell_z) const noexcept {
    const auto lower = table_.permute(wrapping_add(p, cell_y));
    const auto upper = table_.permute(wrapping_add(wrapping_add(p, cell_y), 1));
    const auto lower_x = table_.permute(wrapping_add(q, cell_y));
    const auto upper_x = table_.permute(wrapping_add(wrapping_add(q, cell_y), 1));
    const std::array<std::int32_t, 8> rows{lower, lower_x, upper, upper_x,
                                           lower, lower_x, upper, upper_x};
    std::array<std::int32_t, 8> indices{};
    for (std::size_t i = 0; i < indices.size(); ++i) {
      const auto mixed = wrapping_add(wrapping_add(rows[i], cell_z), static_cast<std::int32_t>(i / 4));
      indices[i] = table_.permute(mixed) & 15;
    }
    return indices;
  }

  [[nodiscard]] std::array<std::array<float, 3>, 8> gradients(std::array<std::int32_t, 3> cell) const noexcept {
    return gradients_at(table_.permute(cell[0]), table_.permute(wrapping_add(cell[0], 1)), cell[1], cell[2]);
  }

  [[nodiscard]] std::array<std::array<float, 3>, 8> gradients_at(std::int32_t p, std::int32_t q,
                                                                 std::int32_t cell_y,
                                                                 std::int32_t cell_z) const noexcept {
    std::array<std::array<float, 3>, 8> out{};
    const auto indices = gradient_indices_at(p, q, cell_y, cell_z);
    for (std::size_t i = 0; i < out.size(); ++i) {
      out[i] = kPerlinGradients[static_cast<std::size_t>(indices[i])];
    }
    return out;
  }

  [[nodiscard]] static std::array<float, 8> corner_values(std::array<std::array<float, 3>, 8> gradients,
                                                          std::array<float, 3> point) noexcept {
    std::array<float, 8> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
      values[i] = dot(gradients[i], {point[0] - static_cast<float>(i & 1),
                                     point[1] - static_cast<float>((i >> 1) & 1),
                                     point[2] - static_cast<float>((i >> 2) & 1)});
    }
    return values;
  }

  [[nodiscard]] float sample(std::array<std::int32_t, 3> cell, std::array<float, 3> point,
                             float interpolation_y) const noexcept {
    const auto values = corner_values(gradients(cell), point);
    return lerp3({smoothstep(point[0]), smoothstep(interpolation_y), smoothstep(point[2])}, values);
  }

  GradientTable table_;
};

struct NoiseLayer {
  std::shared_ptr<const Noise> noise;
  double frequency = 0.0;
  float amplitude = 0.0f;
};

class NoiseStack;

struct NanRange {};

class NoiseStack final : public Noise {
public:
  [[nodiscard]] const std::vector<NoiseLayer>& layers() const noexcept { return layers_; }
  [[nodiscard]] std::array<float, 2> range() const noexcept override { return range_; }
  [[nodiscard]] float get2(double x, double z) const noexcept override {
    float value = 0.0f;
    for (const auto& layer : layers_) {
      value += layer.amplitude * layer.noise->get2(x * layer.frequency, z * layer.frequency);
    }
    return value;
  }
  [[nodiscard]] float get3(double x, double y, double z) const noexcept override {
    float value = 0.0f;
    for (const auto& layer : layers_) {
      value += layer.amplitude *
               layer.noise->get3(x * layer.frequency, y * layer.frequency, z * layer.frequency);
    }
    return value;
  }

private:
  friend class NoiseStackBuilder;
  NoiseStack(std::vector<NoiseLayer> layers, std::array<float, 2> range)
      : layers_(std::move(layers)), range_(range) {}

  std::vector<NoiseLayer> layers_;
  std::array<float, 2> range_{};
};

struct NoiseStackResult {
  std::optional<NoiseStack> value;
  std::optional<NanRange> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

class NoiseStackBuilder {
public:
  NoiseStackBuilder& add(std::shared_ptr<const Noise> noise, double frequency, float amplitude) {
    layers_.push_back({std::move(noise), frequency, amplitude});
    return *this;
  }

  // Flattening rescales every existing layer before subsequent sampling.
  NoiseStackBuilder& add_stack(const NoiseStack& stack, double frequency, float amplitude) {
    for (const auto& layer : stack.layers_) {
      layers_.push_back({layer.noise, layer.frequency * frequency, layer.amplitude * amplitude});
    }
    return *this;
  }

  [[nodiscard]] NoiseStackResult build() const;

private:
  std::vector<NoiseLayer> layers_;
};

[[nodiscard]] inline double modifier(const std::vector<double>& modifiers, std::size_t index) noexcept {
  return modifiers.empty() ? 1.0 : modifiers[index];
}

[[nodiscard]] inline std::vector<OctaveInfo> build_octaves(std::int32_t base, double amplitude,
                                                           std::int32_t count, bool normalize,
                                                           const std::vector<double>& modifiers) {
  double frequency = power_of_two(base);
  if (normalize) amplitude *= power_of_two(count - 1) / (power_of_two(count) - 1.0);
  std::vector<OctaveInfo> result;
  result.reserve(static_cast<std::size_t>(count));
  for (std::int32_t index = 0; index < count; ++index) {
    const double multiplier = modifier(modifiers, static_cast<std::size_t>(index));
    if (multiplier != 0.0) {
      result.push_back({wrapping_add(base, index), frequency, amplitude * multiplier});
    }
    frequency *= 2.0;
    amplitude *= 0.5;
  }
  return result;
}

// Sequential DoubleStream.sum: compensated sum with an uncorrected sum to
// recover infinity when the compensation arithmetic produces NaN.
[[nodiscard]] inline double sum_abs(const std::vector<OctaveInfo>& octaves) noexcept {
  double sum = 0.0;
  double correction = 0.0;
  double simple = 0.0;
  for (const auto& octave : octaves) {
    const double value = std::fabs(octave.amplitude);
    const double adjusted = value - correction;
    const double next = sum + adjusted;
    correction = (next - sum) - adjusted;
    sum = next;
    simple += value;
  }
  const double result = sum - correction;
  return std::isnan(result) && std::isinf(simple) ? simple : result;
}

[[nodiscard]] inline double normalization_factor(double sum,
                                                 const std::vector<OctaveInfo>& octaves) noexcept {
  double variance = 0.0;
  for (const auto& octave : octaves) {
    const double deviation = kNoiseDeviation * std::fabs(octave.amplitude);
    variance += deviation * deviation;
  }
  const double deviation = std::sqrt(variance);
  if (deviation == 0.0) return 0.0;
  return (sum * (1.0 / 3.0)) / (deviation * std::sqrt(2.0));
}

[[nodiscard]] inline double parity_factor(double base_amplitude, std::int32_t count,
                                          const std::vector<double>& modifiers) noexcept {
  std::int32_t first = std::numeric_limits<std::int32_t>::max();
  std::int32_t last = std::numeric_limits<std::int32_t>::min();
  for (std::int32_t index = 0; index < count; ++index) {
    if (modifier(modifiers, static_cast<std::size_t>(index)) != 0.0) {
      first = std::min(first, index);
      last = std::max(last, index);
    }
  }
  const auto distance = wrapping_add(wrapping_sub(last, first), 1);
  return base_amplitude * 0.5 * (1.0 / 3.0) / (0.1 * (1.0 + 1.0 / static_cast<double>(distance)));
}

} // namespace normal_detail

struct NoiseStackBuildResult {
  std::optional<normal_detail::NoiseStack> value;
  std::optional<NoiseBuildError> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

struct NormalNoiseResult;

// Defined before NormalNoise so parameters_ is a complete data member.
class NormalNoiseBuilder {
public:
  NormalNoiseBuilder& set_base_amplitude(double amplitude) noexcept {
    base_amplitude_ = amplitude;
    return *this;
  }
  NormalNoiseBuilder& set_base_octave(std::int32_t octave) noexcept {
    base_octave_ = octave;
    return *this;
  }
  NormalNoiseBuilder& set_normalization(Normalization normalization) noexcept {
    normalization_ = normalization;
    return *this;
  }
  [[nodiscard]] std::optional<NoiseBuildError> set_octave_count(std::int32_t count) noexcept;
  [[nodiscard]] std::optional<NoiseBuildError> set_amplitude_modifier(std::int32_t index, double value);
  [[nodiscard]] NormalNoiseResult build() const;

private:
  friend class NormalNoise;
  double base_amplitude_ = 1.0;
  std::int32_t base_octave_ = 0;
  std::int32_t octave_count_ = 1;
  Normalization normalization_ = Normalization::Enabled;
  std::vector<double> modifiers_;
};

class NormalNoise {
public:
  [[nodiscard]] static NormalNoiseBuilder builder() noexcept;
  [[nodiscard]] const std::vector<OctaveInfo>& octaves() const noexcept { return octaves_; }
  [[nodiscard]] double normalization_factor() const noexcept { return normalization_factor_; }
  [[nodiscard]] std::array<float, 2> range() const noexcept { return range_; }

  [[nodiscard]] NoiseStackBuildResult create(LegacyRandom& random) const;
  [[nodiscard]] NoiseStackBuildResult create_for_legacy_nether_biome(LegacyRandom& random) const;
  [[nodiscard]] static NormalNoiseResult create_parity(std::int32_t base_octave,
                                                       std::span<const double> amplitudes);

private:
  friend class NormalNoiseBuilder;
  NormalNoise(NormalNoiseBuilder parameters, std::vector<OctaveInfo> octaves, double factor,
              std::array<float, 2> range);

  NormalNoiseBuilder parameters_;
  std::vector<OctaveInfo> octaves_;
  double normalization_factor_ = 0.0;
  std::array<float, 2> range_{};
};

struct NormalNoiseResult {
  std::optional<NormalNoise> value;
  std::optional<NoiseBuildError> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

[[nodiscard]] NoiseStackBuildResult create_legacy_fbm(LegacyRandom& random, std::int32_t base_octave,
                                                      std::span<const double> amplitudes);

namespace normal_detail {

[[nodiscard]] inline NoiseStackResult NoiseStackBuilder::build() const {
  std::array<float, 2> range{0.0f, 0.0f};
  for (const auto& layer : layers_) {
    const auto bounds = layer.noise->range();
    if (std::isnan(layer.amplitude)) return {std::nullopt, NanRange{}};
    std::array<float, 2> scaled{};
    if (std::isnan(bounds[0]) || std::isnan(bounds[1])) {
      scaled = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
    } else {
      // Interval.mulBound defines zero times infinity as positive zero.
      const auto product = [amplitude = layer.amplitude](float v) noexcept {
        return (v == 0.0f || amplitude == 0.0f) ? 0.0f : v * amplitude;
      };
      const float a = product(bounds[0]);
      const float b = product(bounds[1]);
      if (a < b) {
        scaled = {a, b};
      } else if (a > b) {
        scaled = {b, a};
      } else if (a == 0.0f) {
        scaled = {std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b)),
                  std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b))};
      } else {
        scaled = {a, b};
      }
    }
    range = {range[0] + scaled[0], range[1] + scaled[1]};
    if (std::isnan(range[0]) || std::isnan(range[1])) {
      range = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
    }
    // Interval.of interns [0,1], including a supplied negative zero.
    if (range[0] == 0.0f && range[1] == 1.0f) range[0] = 0.0f;
  }
  return {NoiseStack(layers_, range), std::nullopt};
}

[[nodiscard]] inline NoiseStackBuildResult to_build_result(NoiseStackResult&& result) noexcept {
  if (result.ok()) return {std::move(*result.value), std::nullopt};
  return {std::nullopt, NoiseBuildError::NanRange};
}

} // namespace normal_detail

inline NormalNoiseBuilder NormalNoise::builder() noexcept { return {}; }

inline NormalNoise::NormalNoise(NormalNoiseBuilder parameters, std::vector<OctaveInfo> octaves,
                                double factor, std::array<float, 2> range)
    : parameters_(std::move(parameters)),
      octaves_(std::move(octaves)),
      normalization_factor_(factor),
      range_(range) {}

inline std::optional<NoiseBuildError> NormalNoiseBuilder::set_octave_count(std::int32_t count) noexcept {
  if (!modifiers_.empty()) return NoiseBuildError::CountAfterModifiers;
  octave_count_ = count;
  return std::nullopt;
}

inline std::optional<NoiseBuildError> NormalNoiseBuilder::set_amplitude_modifier(std::int32_t index,
                                                                                double value) {
  if (index < 0 || index >= octave_count_) return NoiseBuildError::ModifierIndex;
  if (octave_count_ > normal_detail::kMaxBuilderOctaves) return NoiseBuildError::TooManyOctaves;
  if (modifiers_.empty()) modifiers_.resize(static_cast<std::size_t>(octave_count_), 1.0);
  modifiers_[static_cast<std::size_t>(index)] = value;
  return std::nullopt;
}

inline NormalNoiseResult NormalNoiseBuilder::build() const {
  if (octave_count_ < 0) return {std::nullopt, NoiseBuildError::NegativeOctaveCount};
  if (octave_count_ > normal_detail::kMaxBuilderOctaves) return {std::nullopt, NoiseBuildError::TooManyOctaves};
  auto octaves = normal_detail::build_octaves(base_octave_, base_amplitude_, octave_count_,
                                              normalization_ != Normalization::Disabled, modifiers_);
  double sum = normal_detail::sum_abs(octaves);
  double factor = normal_detail::normalization_factor(sum, octaves);
  if (normalization_ == Normalization::Legacy && factor != 0.0) {
    const double legacy = normal_detail::parity_factor(base_amplitude_, octave_count_, modifiers_);
    sum *= legacy / factor;
    factor = legacy;
  }
  const float bound = static_cast<float>(sum * (1.0 / 3.0) * 6.0);
  if (std::isnan(bound)) return {std::nullopt, NoiseBuildError::NanRange};
  if (bound < 0.0f) return {std::nullopt, NoiseBuildError::InvertedRange};
  return {NormalNoise(*this, std::move(octaves), factor, {-bound, bound}), std::nullopt};
}

inline NoiseStackBuildResult create_legacy_fbm(LegacyRandom& random, std::int32_t base_octave,
                                               std::span<const double> amplitudes) {
  if (amplitudes.size() > static_cast<std::size_t>(normal_detail::kMaxBuilderOctaves)) {
    return {std::nullopt, NoiseBuildError::TooManyOctaves};
  }
  const auto zero_index = normal_detail::wrapping_neg(base_octave);
  if (normal_detail::wrapping_sub(zero_index, 1) >= normal_detail::kMaxBuilderOctaves) {
    return {std::nullopt, NoiseBuildError::LegacyWorkLimit};
  }
  const auto count = static_cast<std::int32_t>(amplitudes.size());
  std::vector<std::optional<normal_detail::PerlinNoise>> levels(amplitudes.size());
  normal_detail::PerlinNoise zero_noise(random);
  if (zero_index >= 0 && zero_index < count &&
      amplitudes[static_cast<std::size_t>(zero_index)] != 0.0) {
    levels[static_cast<std::size_t>(zero_index)] = std::move(zero_noise);
  }
  // The legacy initializer consumes the parent stream in reverse octave order.
  if (zero_index > 0) {
    for (std::int64_t index = static_cast<std::int64_t>(zero_index) - 1; index >= 0; --index) {
      const auto slot = static_cast<std::size_t>(index);
      if (index < count && amplitudes[slot] != 0.0) {
        levels[slot].emplace(random);
      } else {
        random.consume_count(262);
      }
    }
  }
  std::size_t present = 0;
  std::size_t nonzero = 0;
  for (std::size_t i = 0; i < amplitudes.size(); ++i) {
    if (levels[i].has_value()) ++present;
    if (amplitudes[i] != 0.0) ++nonzero;
  }
  if (present != nonzero) return {std::nullopt, NoiseBuildError::MissingNoiseLevels};
  if (zero_index < count - 1) return {std::nullopt, NoiseBuildError::PositiveLegacyOctaves};
  double frequency = normal_detail::power_of_two(normal_detail::wrapping_neg(zero_index));
  double amplitude = normal_detail::power_of_two(count - 1) /
                     (normal_detail::power_of_two(count) - 1.0);
  normal_detail::NoiseStackBuilder builder;
  for (std::size_t i = 0; i < levels.size(); ++i) {
    if (levels[i]) {
      builder.add(std::make_shared<normal_detail::PerlinNoise>(std::move(*levels[i])), frequency,
                  static_cast<float>(amplitude * amplitudes[i]));
    }
    frequency *= 2.0;
    amplitude /= 2.0;
  }
  return normal_detail::to_build_result(builder.build());
}

inline NoiseStackBuildResult NormalNoise::create(LegacyRandom& random) const {
  // Even an empty stack consumes both positional forks.
  auto first = normal_detail::fork_positional_random(random);
  auto second = normal_detail::fork_positional_random(random);
  normal_detail::NoiseStackBuilder builder;
  for (const auto& octave : octaves_) {
    const auto name = octave.seed();
    auto first_source = first.from_hash_of(name);
    auto second_source = second.from_hash_of(name);
    const float amplitude = static_cast<float>(normalization_factor_ * octave.amplitude);
    builder.add(std::make_shared<normal_detail::PerlinNoise>(first_source), octave.frequency, amplitude);
    builder.add(std::make_shared<normal_detail::PerlinNoise>(second_source),
                octave.frequency * normal_detail::kSecondFrequency, amplitude);
  }
  return normal_detail::to_build_result(builder.build());
}

inline NoiseStackBuildResult NormalNoise::create_for_legacy_nether_biome(LegacyRandom& random) const {
  std::vector<double> defaults;
  std::span<const double> modifiers;
  if (parameters_.modifiers_.empty()) {
    defaults.assign(static_cast<std::size_t>(parameters_.octave_count_), 1.0);
    modifiers = defaults;
  } else {
    modifiers = parameters_.modifiers_;
  }
  auto first = create_legacy_fbm(random, parameters_.base_octave_, modifiers);
  if (!first.ok()) return {std::nullopt, first.error};
  auto second = create_legacy_fbm(random, parameters_.base_octave_, modifiers);
  if (!second.ok()) return {std::nullopt, second.error};
  const float amplitude = static_cast<float>(normalization_factor_ * parameters_.base_amplitude_);
  normal_detail::NoiseStackBuilder builder;
  builder.add_stack(*first.value, 1.0, amplitude);
  builder.add_stack(*second.value, normal_detail::kSecondFrequency, amplitude);
  return normal_detail::to_build_result(builder.build());
}

inline NormalNoiseResult NormalNoise::create_parity(std::int32_t base_octave,
                                                    std::span<const double> amplitudes) {
  if (amplitudes.empty()) return {std::nullopt, NoiseBuildError::EmptyAmplitudes};
  if (amplitudes.size() > static_cast<std::size_t>(normal_detail::kMaxBuilderOctaves)) {
    return {std::nullopt, NoiseBuildError::TooManyOctaves};
  }
  const std::vector<double> modifiers(amplitudes.begin(), amplitudes.end());
  const auto count = static_cast<std::int32_t>(modifiers.size());
  const auto octaves = normal_detail::build_octaves(base_octave, 1.0, count, true, modifiers);
  const double factor = normal_detail::normalization_factor(normal_detail::sum_abs(octaves), octaves);
  const double base_amplitude =
      factor == 0.0 ? 1.0 : normal_detail::parity_factor(1.0, count, modifiers) / factor;
  NormalNoiseBuilder builder;
  builder.set_base_octave(base_octave).set_base_amplitude(base_amplitude);
  (void)builder.set_octave_count(count);
  for (std::int32_t i = 0; i < count; ++i) {
    (void)builder.set_amplitude_modifier(i, modifiers[static_cast<std::size_t>(i)]);
  }
  return builder.build();
}

} // namespace facile::core
