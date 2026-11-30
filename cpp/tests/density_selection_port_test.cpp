#include "facile/core/density_selection.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace facile::core;

namespace {

bool require(bool condition, const char* message) {
  if (!condition) std::cerr << message << '\n';
  return condition;
}

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

bool same_bits(float actual, float expected) { return bits(actual) == bits(expected); }

float from_bits(std::uint32_t value) { return std::bit_cast<float>(value); }

SelectionDensityVolume volume(std::array<std::int32_t, 3> sizes) {
  auto result = SelectionDensityVolume::create(sizes, {0, 0, 0}, {1, 1, 1});
  if (!result.value) throw std::runtime_error("test volume creation failed");
  return *result.value;
}

SelectionSamplerPtr constant(float value) { return std::make_shared<SelectionConstantSampler>(value); }

class ColumnSampler final : public SelectionSampler {
 public:
  explicit ColumnSampler(std::vector<float> values) : values_(std::move(values)) {}

  SelectionScalarResult sample_value(SelectionSamplerContext&,
                                     const SelectionPosition& position) const override {
    const auto y = static_cast<std::size_t>(position[1]);
    if (y >= values_.size()) {
      return SelectionScalarResult::fail(SelectionSampleError::plain(SelectionSampleError::Kind::ZeroGradientPeriod));
    }
    return SelectionScalarResult::ok(values_[y]);
  }

  SelectionVolumeResult sample_needed(SelectionSamplerContext&, std::span<float> buffer,
                                      SelectionDensityVolume,
                                      std::span<const std::uint64_t> needed) const override {
    last_mask_ = needed.empty() ? 0 : needed[0];
    for (std::size_t y = 0; y < values_.size() && y < buffer.size(); ++y) {
      if ((*last_mask_ >> y) & 1u) buffer[y] = values_[y];
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<std::uint64_t> last_mask() const noexcept { return last_mask_; }

 private:
  std::vector<float> values_;
  mutable std::optional<std::uint64_t> last_mask_;
};

class FailingSampler final : public SelectionSampler {
 public:
  SelectionScalarResult sample_value(SelectionSamplerContext&,
                                     const SelectionPosition&) const override {
    return SelectionScalarResult::fail(SelectionSampleError::plain(SelectionSampleError::Kind::ZeroGradientPeriod));
  }

  SelectionVolumeResult sample_volume(SelectionSamplerContext&, std::span<float>,
                                      SelectionDensityVolume) const override {
    return SelectionSampleError::plain(SelectionSampleError::Kind::ZeroGradientPeriod);
  }
};

}  // namespace

int main() {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  SelectionSamplerContext context;

  // 1. Half-open contains(): NaN and empty intervals never match.
  RangeChoiceSampler boundaries(constant(0.0f), -1.0f, 1.5f, constant(3.0f), constant(7.0f));
  RangeChoiceSampler empty(constant(0.0f), 0.0f, 0.0f, constant(3.0f), constant(7.0f));
  if (!require(boundaries.contains(-1.0f) && boundaries.contains(0.0f) &&
                   !boundaries.contains(1.5f) && !boundaries.contains(nan) &&
                   !empty.contains(0.0f),
               "range contains")) {
    return 1;
  }

  // 2. Scalar choice: [0, 1) picks 3, everything else picks 7.
  auto scalar_selector = std::make_shared<ColumnSampler>(std::vector<float>{0.0f, 0.5f, 1.0f, nan});
  RangeChoiceSampler scalar(scalar_selector, 0.0f, 1.0f, constant(3.0f), constant(7.0f));
  {
    bool ok = true;
    for (int y = 0; y < 4; ++y) {
      auto result = scalar.sample_value(context, {0, y, 0});
      const float expected = y < 2 ? 3.0f : 7.0f;
      if (result.error || !same_bits(result.value, expected)) ok = false;
    }
    if (!require(ok, "scalar range choice")) return 1;
  }

  // 3. Bulk choice copies branch bits, including a NaN payload and signed zero.
  auto bit_selector = std::make_shared<ColumnSampler>(
      std::vector<float>{from_bits(0x00000000u), from_bits(0x3f800000u), from_bits(0xffc00000u)});
  auto inside = std::make_shared<ColumnSampler>(
      std::vector<float>{from_bits(0x80000000u), from_bits(0x7fc01234u), from_bits(0x3f800000u)});
  auto outside = std::make_shared<ColumnSampler>(
      std::vector<float>{from_bits(0x7fa00001u), from_bits(0xffc05678u), from_bits(0x00000000u)});
  RangeChoiceSampler bit_choice(bit_selector, 0.0f, 1.0f, inside, outside);
  {
    std::vector<float> buffer(3, 19.0f);
    auto error = bit_choice.sample_volume(context, buffer, volume({1, 3, 1}));
    const std::array<std::uint32_t, 3> expected{0x80000000u, 0xffc05678u, 0x00000000u};
    bool ok = !error;
    for (std::size_t i = 0; i < expected.size(); ++i) {
      if (bits(buffer[i]) != expected[i]) ok = false;
    }
    if (!require(ok, "bitwise bulk choice")) return 1;
  }

  // 4. The in-range branch is sampled first; an oversized buffer is rejected.
  RangeChoiceSampler failing(constant(0.0f), 0.0f, 1.0f, constant(3.0f),
                             std::make_shared<FailingSampler>());
  {
    std::vector<float> buffer{19.0f};
    auto error = failing.sample_volume(context, buffer, volume({1, 1, 1}));
    bool ok = error && error->kind == SelectionSampleError::Kind::ZeroGradientPeriod &&
              same_bits(buffer[0], 3.0f);
    std::vector<float> too_long{19.0f, 19.0f};
    error = failing.sample_volume(context, too_long, volume({1, 1, 1}));
    ok = ok && error && error->kind == SelectionSampleError::Kind::ExactBufferSizeRequired &&
         same_bits(too_long[0], 19.0f) && same_bits(too_long[1], 19.0f);
    if (!require(ok, "range error order and exact buffer")) return 1;
  }

  // 5. Scalar lerp shortcuts at alpha 0 and 1, including negative zero.
  auto scalar_alpha = std::make_shared<ColumnSampler>(
      std::vector<float>{0.0f, 1.0f, 0.5f, -0.0f, nan});
  LerpSampler scalar_lerp(scalar_alpha, DensityValue::constant(2.0f), DensityValue::constant(10.0f));
  {
    const std::array<float, 4> expected{2.0f, 10.0f, 6.0f, 2.0f};
    bool ok = true;
    for (std::size_t y = 0; y < expected.size(); ++y) {
      auto result = scalar_lerp.sample_value(context, {0, static_cast<std::int32_t>(y), 0});
      if (result.error || !same_bits(result.value, expected[y])) ok = false;
    }
    auto last = scalar_lerp.sample_value(context, {0, 4, 0});
    ok = ok && !last.error && std::isnan(last.value);
    if (!require(ok, "scalar lerp")) return 1;
  }

  // 6. Bulk lerp skips the Ys its endpoints are not read at: masks 0b11101 and 0b11110.
  auto bulk_alpha = std::make_shared<ColumnSampler>(
      std::vector<float>{0.0f, 1.0f, 0.25f, 0.5f, nan});
  auto low = std::make_shared<ColumnSampler>(std::vector<float>(5, 4.0f));
  auto high = std::make_shared<ColumnSampler>(std::vector<float>(5, 12.0f));
  LerpSampler bulk_lerp(bulk_alpha, DensityValue::sampler(low), DensityValue::sampler(high));
  {
    std::vector<float> buffer(5, 19.0f);
    auto error = bulk_lerp.sample_volume(context, buffer, volume({1, 5, 1}));
    const std::array<float, 4> expected{4.0f, 12.0f, 6.0f, 8.0f};
    bool ok = !error;
    for (std::size_t i = 0; i < expected.size(); ++i) {
      if (!same_bits(buffer[i], expected[i])) ok = false;
    }
    ok = ok && std::isnan(buffer[4]) && low->last_mask().value_or(0) == 29 &&
         high->last_mask().value_or(0) == 30;
    if (!require(ok, "bulk lerp and needed masks")) return 1;
  }

  // 7. DensityValue::needed marks Y 1 and 3 for alpha {-0, 1, -0, 2} with reads a != 0.
  {
    std::array<float, 4> alphas{0.0f, 1.0f, -0.0f, 2.0f};
    DensityValue value = DensityValue::sampler(std::make_shared<ColumnSampler>(std::vector<float>(4, 1.0f)));
    auto mask = value.needed(std::span<const float>(alphas.data(), alphas.size()), volume({1, 4, 1}),
                             +[](float a) { return a != 0.0f; });
    DensityValue literal = DensityValue::constant(5.0f);
    bool ok = mask && mask->size() == 1 && (*mask)[0] == 10u;
    ok = ok && !literal
                    .needed(std::span<const float>(alphas.data(), alphas.size()), volume({1, 4, 1}),
                            +[](float a) { return a != 0.0f; })
                    .has_value();
    if (!require(ok, "density value needed mask")) return 1;
  }

  // 8. Compiled interval selection needs thresholds.size() + 1 branches, at most 256.
  {
    const std::vector<SelectionSamplerPtr> three{constant(1.0f), constant(2.0f), constant(3.0f)};
    const std::vector<SelectionSamplerPtr> too_many(257, constant(1.0f));
    bool ok = IntervalSelectSampler::make(constant(0.0f), {0.0f, 1.0f}, three).ok();
    ok = ok && !IntervalSelectSampler::make(constant(0.0f), {}, {}).ok();
    ok = ok && !IntervalSelectSampler::make(constant(0.0f), {0.0f}, three).ok();
    ok = ok && !IntervalSelectSampler::make(constant(0.0f), std::vector<float>(256, 0.0f), too_many).ok();
    if (!require(ok, "interval validation")) return 1;
  }

  // 9. Threshold order is preserved: value < threshold selects branch index.
  {
    auto input = std::make_shared<ColumnSampler>(
        std::vector<float>{-1.0f, 0.0f, 0.5f, 1.0f, nan});
    auto result = IntervalSelectSampler::make(input, {0.0f, 1.0f},
                                              {constant(7.0f), constant(8.0f), constant(9.0f)});
    const std::array<float, 5> expected{7.0f, 8.0f, 8.0f, 9.0f, 9.0f};
    bool ok = result.ok();
    if (ok) {
      for (std::size_t y = 0; y < expected.size(); ++y) {
        auto sampled = result.value->sample_value(context, {0, static_cast<std::int32_t>(y), 0});
        if (sampled.error || !same_bits(sampled.value, expected[y])) ok = false;
      }
    }
    if (!require(ok, "interval scalar selection")) return 1;
  }

  // 10. Bulk intervals evaluate every branch, so the failing branch errors
  // even when the selector picks the constant one; the selector output stays.
  {
    auto failing_branch = std::make_shared<FailingSampler>();
    bool ok = true;
    for (auto [selector, expected] : {std::pair{-3.0f, -3.0f}, std::pair{3.0f, 3.0f}}) {
      auto result = IntervalSelectSampler::make(constant(selector), {0.0f},
                                                {constant(7.0f), failing_branch});
      if (!result.ok()) {
        ok = false;
        continue;
      }
      std::vector<float> buffer{19.0f};
      auto error = result.value->sample_volume(context, buffer, volume({1, 1, 1}));
      if (!error || error->kind != SelectionSampleError::Kind::ZeroGradientPeriod ||
          !same_bits(buffer[0], expected)) {
        ok = false;
      }
    }
    if (!require(ok, "interval bulk evaluates all branches and keeps selector")) return 1;
  }

  std::cout << "ok\n";
  return 0;
}
