#include "facile/core/density_rounding.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

namespace {

class ConstantSampler final : public facile::core::DensitySampler {
 public:
  explicit ConstantSampler(float value) : value_(value) {}

  [[nodiscard]] facile::core::SampleResult sample_value(
      facile::core::SamplerContext&,
      const std::array<std::int32_t, 3>&) const override {
    return facile::core::SampleResult::ok(value_);
  }

 private:
  float value_;
};

class RecordingSampler final : public facile::core::DensitySampler {
 public:
  RecordingSampler(float value, std::vector<int>& log, int id)
      : value_(value), log_(log), id_(id) {}

  [[nodiscard]] facile::core::SampleResult sample_value(
      facile::core::SamplerContext&,
      const std::array<std::int32_t, 3>&) const override {
    log_.push_back(id_);
    return facile::core::SampleResult::ok(value_);
  }

 private:
  float value_;
  std::vector<int>& log_;
  int id_;
};

}  // namespace

int main() {
  using namespace facile::core;

  if (round_mode_integer(RoundMode::Floor, 2.7f) != 2.0f ||
      round_mode_integer(RoundMode::Floor, -2.3f) != -3.0f ||
      round_mode_integer(RoundMode::Ceil, 2.3f) != 3.0f ||
      round_mode_integer(RoundMode::Ceil, -2.7f) != -2.0f) {
    std::cerr << "floor/ceil\n";
    return 1;
  }

  if (round_mode_integer(RoundMode::Truncate, 2.7f) != 2.0f ||
      round_mode_integer(RoundMode::Truncate, -2.7f) != -2.0f ||
      !std::signbit(round_mode_integer(RoundMode::Truncate, -0.0f))) {
    std::cerr << "truncate\n";
    return 1;
  }

  if (round_mode_integer(RoundMode::Round, 0.5f) != 1.0f ||
      round_mode_integer(RoundMode::Round, 2.5f) != 3.0f ||
      round_mode_integer(RoundMode::Round, -2.5f) != -2.0f ||
      round_mode_integer(RoundMode::Round, -0.5f) != 0.0f) {
    std::cerr << "round ties\n";
    return 1;
  }

  if (round_mode_integer(RoundMode::Round, std::numeric_limits<float>::quiet_NaN()) != 0.0f ||
      round_mode_integer(RoundMode::Round, std::numeric_limits<float>::infinity()) != 2147483648.0f ||
      round_mode_integer(RoundMode::Round, -std::numeric_limits<float>::infinity()) != -2147483648.0f ||
      round_mode_integer(RoundMode::Round, 1.0e20f) != 2147483648.0f) {
    std::cerr << "round NaN/saturation\n";
    return 1;
  }

  if (round_mode_apply(RoundMode::Floor, 3.7f, 0.0f) != 3.7f ||
      round_mode_apply(RoundMode::Floor, 3.7f, -0.0f) != 3.7f) {
    std::cerr << "zero multiple\n";
    return 1;
  }

  if (round_mode_apply(RoundMode::Floor, 7.3f, 2.0f) != 6.0f ||
      round_mode_apply(RoundMode::Round, 5.0f, 2.0f) != 6.0f ||
      round_mode_apply(RoundMode::Ceil, -5.0f, 2.0f) != -4.0f) {
    std::cerr << "apply\n";
    return 1;
  }

  {
    std::vector<int> order;
    RoundSampler sampler(RoundMode::Round,
                         std::make_shared<RecordingSampler>(5.0f, order, 1),
                         std::make_shared<RecordingSampler>(2.0f, order, 2));
    SamplerContext context;
    const auto sampled = sampler.sample_value(context, {1, 2, 3});
    if (sampled.error || sampled.value != 6.0f || order != std::vector<int>{1, 2}) {
      std::cerr << "sampler value/order\n";
      return 1;
    }
  }

  const auto volume = DensityVolume::make({2, 2, 1}, {0, 0, 0}, {1, 1, 1});
  if (!volume) {
    std::cerr << "volume\n";
    return 1;
  }
  {
    RoundSampler sampler(RoundMode::Floor, std::make_shared<ConstantSampler>(2.6f));
    SamplerContext context;
    std::array<float, 6> output{9.0f, 9.0f, 9.0f, 9.0f, 9.0f, 9.0f};
    const auto error = sampler.sample_volume(context, output, *volume);
    std::array<float, 3> short_output{0.0f, 0.0f, 0.0f};
    const auto short_error = sampler.sample_volume(context, short_output, *volume);
    const std::array<float, 6> expected{2.0f, 2.0f, 2.0f, 2.0f, 9.0f, 9.0f};
    if (error || output != expected || !short_error || *short_error != SampleError::Volume) {
      std::cerr << "volume floor/whole buffer\n";
      return 1;
    }
  }
  {
    RoundSampler sampler(RoundMode::Round, std::make_shared<ConstantSampler>(5.0f),
                         std::make_shared<ConstantSampler>(2.0f));
    SamplerContext context;
    std::array<float, 4> output{};
    const auto error = sampler.sample_volume(context, output, *volume);
    std::array<float, 5> long_output{};
    const auto exact_error = sampler.sample_volume(context, long_output, *volume);
    const std::array<float, 4> expected{6.0f, 6.0f, 6.0f, 6.0f};
    if (error || output != expected || !exact_error ||
        *exact_error != SampleError::ExactBufferSizeRequired) {
      std::cerr << "volume multiple/exact buffer\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
