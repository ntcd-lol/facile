#include "facile/core/density_power.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <variant>
#include <vector>

namespace {

using namespace facile::core;

bool near(float actual, float expected) {
  return std::fabs(actual - expected) <= 1.0e-6f * std::fmax(1.0f, std::fabs(expected));
}

#define FAIL(msg) do { std::cerr << (msg) << '\n'; return 1; } while (false)

class RecordingSampler final : public DensitySampler {
 public:
  RecordingSampler(float value, int id, std::vector<int>& log) : value_(value), id_(id), log_(&log) {}
  ValueResult sample_value(SamplerContext&, DensityPosition) const override {
    log_->push_back(id_);
    return {value_, std::nullopt};
  }
 private:
  float value_;
  int id_;
  std::vector<int>* log_;
};

class FailingSampler final : public DensitySampler {
 public:
  explicit FailingSampler(SampleError error) : error_(error) {}
  ValueResult sample_value(SamplerContext&, DensityPosition) const override {
    return {0.0f, error_};
  }
 private:
  SampleError error_;
};

}  // namespace

int main() {
  using namespace facile::core;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();

  // java_power: Java special cases before the libm call.
  {
    if (java_power(nan, 0.0) != 1.0) FAIL("java_power zero exponent");
    if (!std::isnan(java_power(2.0, nan))) FAIL("java_power NaN exponent");
    if (!std::isnan(java_power(1.0, inf))) FAIL("java_power unit base with infinite exponent");
    if (java_power(-2.0, 3.0) != -8.0) FAIL("java_power negative base");
  }

  // PowerSampler::sample_value, including zero base with zero exponent.
  {
    SamplerContext context;
    PowerSampler sampler(std::make_shared<ConstantSampler>(-2.0f),
                         std::make_shared<ConstantSampler>(3.0f));
    const auto result = sampler.sample_value(context, {4, 5, 6});
    if (!result.ok() || !near(result.value, -8.0f)) FAIL("sample_value -2^3");

    PowerSampler zeros(std::make_shared<ConstantSampler>(0.0f),
                       std::make_shared<ConstantSampler>(0.0f));
    const auto zero_result = zeros.sample_value(context, {0, 0, 0});
    if (!zero_result.ok() || zero_result.value != 1.0f) FAIL("sample_value 0^0");
  }

  // Both operands are evaluated, base first.
  {
    SamplerContext context;
    std::vector<int> log;
    PowerSampler sampler(std::make_shared<RecordingSampler>(2.0f, 1, log),
                         std::make_shared<RecordingSampler>(3.0f, 2, log));
    const auto result = sampler.sample_value(context, {0, 0, 0});
    if (!result.ok() || !near(result.value, 8.0f)) FAIL("recorded sample_value");
    if (log != std::vector<int>{1, 2}) FAIL("operand evaluation order");
  }

  // An error from the exponent propagates after the base was sampled.
  {
    SamplerContext context;
    std::vector<int> log;
    PowerSampler sampler(std::make_shared<RecordingSampler>(2.0f, 1, log),
                         std::make_shared<FailingSampler>(SampleError::BufferTooShort));
    const auto result = sampler.sample_value(context, {0, 0, 0});
    if (result.ok() || result.error != SampleError::BufferTooShort) FAIL("exponent error");
    if (log != std::vector<int>{1}) FAIL("base evaluated before exponent error");
  }

  // sample_volume uses a scratch buffer and the Z, X, Y flat layout.
  {
    const auto created = DensityVolume::create({1, 2, 2}, {0, 0, 0}, {1, 1, 1});
    if (!created.ok()) FAIL("volume create");
    const DensityVolume volume = *created.value;
    SamplerContext context;
    PowerSampler sampler(std::make_shared<ConstantSampler>(2.0f),
                         std::make_shared<ConstantSampler>(3.0f));
    std::vector<float> buffer(volume.size(), -1.0f);
    if (sampler.sample_volume(context, buffer, volume).has_value()) FAIL("sample_volume status");
    for (float value : buffer) {
      if (!near(value, 8.0f)) FAIL("sample_volume value");
    }
  }

  // Exact-size requirement is checked before touching the caller's buffer.
  {
    const auto created = DensityVolume::create({1, 2, 2}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume volume = *created.value;
    SamplerContext context;
    PowerSampler sampler(std::make_shared<ConstantSampler>(2.0f),
                         std::make_shared<ConstantSampler>(3.0f));
    std::vector<float> big(volume.size() + 1, -1.0f);
    const auto big_error = sampler.sample_volume(context, big, volume);
    if (!big_error || *big_error != SampleError::ExactBufferSizeRequired) FAIL("oversize buffer error");
    if (big[0] != -1.0f) FAIL("oversize buffer was written");
    std::vector<float> small(volume.size() - 1, -1.0f);
    const auto small_error = sampler.sample_volume(context, small, volume);
    if (!small_error || *small_error != SampleError::BufferTooShort) FAIL("short buffer error");
  }

  // Constant-exponent specializations: abs(0.5), abs(1), abs(2), abs(3).
  {
    SamplerContext context;
    const auto sample = [&](float exponent, float base) {
      auto sampler = compile_constant_exponent(std::make_shared<ConstantSampler>(base), exponent);
      return sampler->sample_value(context, {0, 0, 0}).value;
    };
    if (!near(sample(0.5f, 16.0f), 4.0f)) FAIL("sqrt exponent");
    if (!near(sample(2.0f, 3.0f), 9.0f)) FAIL("square exponent");
    if (!near(sample(3.0f, 3.0f), 27.0f)) FAIL("cube exponent");
    if (!near(sample(1.0f, 7.0f), 7.0f)) FAIL("identity exponent");
  }

  // Negative exponents receive the reciprocal only for sqrt/square/cube.
  {
    SamplerContext context;
    const auto sample = [&](float exponent, float base) {
      auto sampler = compile_constant_exponent(std::make_shared<ConstantSampler>(base), exponent);
      return sampler->sample_value(context, {0, 0, 0}).value;
    };
    if (!near(sample(-0.5f, 16.0f), 0.25f)) FAIL("negative sqrt exponent");
    if (!near(sample(-2.0f, 4.0f), 0.0625f)) FAIL("negative square exponent");
    if (!near(sample(-3.0f, 2.0f), 0.125f)) FAIL("negative cube exponent");
  }

  // abs()==1 selects the identity arm, so -1 is identity wrapped in reciprocal;
  // exponents without a specialization keep vanilla's signed fallback.
  {
    SamplerContext context;
    auto fourth = compile_constant_exponent(std::make_shared<ConstantSampler>(3.0f), 4.0f);
    if (!near(fourth->sample_value(context, {0, 0, 0}).value, 81.0f)) FAIL("fallback exponent");

    auto inverse = compile_constant_exponent(std::make_shared<ConstantSampler>(2.0f), -1.0f);
    if (!near(inverse->sample_value(context, {0, 0, 0}).value, 0.5f)) FAIL("inverse exponent");
    const auto* unary = dynamic_cast<const UnarySampler*>(inverse.get());
    if (unary == nullptr || !std::holds_alternative<UnaryReciprocal>(unary->operation())) {
      FAIL("negative identity should use reciprocal");
    }
    if (dynamic_cast<const ConstantSampler*>(unary->input().get()) == nullptr) {
      FAIL("reciprocal should wrap the identity base");
    }

    auto fallback = compile_constant_exponent(std::make_shared<ConstantSampler>(3.0f), -4.0f);
    if (!near(fallback->sample_value(context, {0, 0, 0}).value, 1.0f / 81.0f)) {
      FAIL("negative fallback value");
    }
    const auto* fallback_unary = dynamic_cast<const UnarySampler*>(fallback.get());
    if (fallback_unary == nullptr ||
        !std::holds_alternative<UnaryPowerExponent>(fallback_unary->operation())) {
      FAIL("negative fallback should keep signed exponent");
    }

    auto negative_zero = compile_constant_exponent(std::make_shared<ConstantSampler>(4.0f), -0.0f);
    if (negative_zero->sample_value(context, {0, 0, 0}).value != 1.0f) FAIL("negative zero exponent");
  }

  std::cout << "ok\n";
  return 0;
}
