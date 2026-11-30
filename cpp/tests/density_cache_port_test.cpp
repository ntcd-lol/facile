#include "facile/core/density_cache.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace {

namespace dc = facile::core::density_cache;

struct CounterSampler final : dc::DensitySampler {
  mutable int calls = 0;
  float value;

  explicit CounterSampler(float v) : value(v) {}

  [[nodiscard]] dc::SampleValueResult sample_value(dc::SamplerContext&, dc::Position) const override {
    ++calls;
    return dc::sample_value_ok(value);
  }
};

struct SequenceSampler final : dc::DensitySampler {
  mutable int calls = 0;

  [[nodiscard]] dc::SampleValueResult sample_value(dc::SamplerContext&, dc::Position) const override {
    ++calls;
    return dc::sample_value_ok(static_cast<float>(calls));
  }
};

struct PositionSampler final : dc::DensitySampler {
  mutable int calls = 0;

  [[nodiscard]] dc::SampleValueResult sample_value(dc::SamplerContext&, dc::Position p) const override {
    ++calls;
    return dc::sample_value_ok(static_cast<float>(p[0]) + 10.0f * static_cast<float>(p[1]) +
                               100.0f * static_cast<float>(p[2]));
  }
};

struct RecursiveProbe final : dc::DensitySampler {
  std::shared_ptr<const dc::DensitySampler> target;
  mutable bool recurse = true;

  [[nodiscard]] dc::SampleValueResult sample_value(dc::SamplerContext& context, dc::Position p) const override {
    if (recurse && target) return target->sample_value(context, p);
    return dc::sample_value_ok(42.0f);
  }
};

struct FailingOnce final : dc::DensitySampler {
  mutable int calls = 0;

  [[nodiscard]] dc::SampleValueResult sample_value(dc::SamplerContext&, dc::Position) const override {
    return dc::sample_value_ok(0.0f);
  }

  [[nodiscard]] std::optional<dc::SampleError> sample_volume(dc::SamplerContext&, std::span<float> buffer,
                                                             const dc::DensityVolume&) const override {
    ++calls;
    if (calls == 1) {
      buffer[0] = 7.0f;
      return dc::SampleError::plain(dc::SampleErrorKind::ZeroGradientPeriod);
    }
    for (auto& value : buffer) value = 9.0f;
    return std::nullopt;
  }
};

} // namespace

int main() {
  auto check = [](bool condition, const char* label) {
    if (!condition) {
      std::cerr << label << '\n';
      return false;
    }
    return true;
  };

  // 1. IDs above 65535 are rejected like Rust's CacheIdOutOfRange.
  {
    auto made = dc::CachingDensitySampler::make(65536, std::make_shared<CounterSampler>(0.0f));
    if (!check(!made.ok() && made.error && made.error->kind == dc::SampleErrorKind::CacheIdOutOfRange,
               "cache id")) {
      return 1;
    }
  }

  // 2. A context without caches passes every sample through to the input.
  {
    const auto input = std::make_shared<CounterSampler>(5.0f);
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    dc::SamplerContext context;
    const auto first = sampler.sample_value(context, {0, 0, 0});
    const auto second = sampler.sample_value(context, {0, 0, 0});
    if (!check(first.ok() && second.ok() && first.value && *first.value == 5.0f && input->calls == 2,
               "uncached pass-through")) {
      return 1;
    }
  }

  // 3. A cached context returns the same scalar without resampling.
  {
    const auto input = std::make_shared<CounterSampler>(42.0f);
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    auto context = dc::SamplerContext::cached();
    const auto first = sampler.sample_value(context, {3, 4, 5});
    const auto second = sampler.sample_value(context, {3, 4, 5});
    if (!check(first.ok() && second.ok() && second.value && *second.value == 42.0f && input->calls == 1,
               "cached scalar")) {
      return 1;
    }
  }

  // 4. BlockPos::pack's 26-bit truncation aliases distant coordinates.
  {
    const auto input = std::make_shared<PositionSampler>();
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    auto context = dc::SamplerContext::cached();
    const auto first = sampler.sample_value(context, {1, 0, 0});
    const auto second = sampler.sample_value(context, {1 + (1 << 26), 0, 0});
    if (!check(first.ok() && second.ok() && first.value && *first.value == 1.0f && second.value &&
               *second.value == 1.0f && input->calls == 1,
               "packed key truncation")) {
      return 1;
    }
  }

  // 5. A repeated volume request reuses the exact-lattice buffer.
  {
    const auto input = std::make_shared<PositionSampler>();
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    const auto volume_result = dc::DensityVolume::make({2, 1, 1}, {0, 0, 0}, {1, 1, 1});
    if (!volume_result.ok()) return 1;
    const auto volume = *volume_result.value;
    auto context = dc::SamplerContext::cached();
    std::vector<float> buffer(2, 99.0f);
    const auto first = sampler.sample_volume(context, std::span<float>(buffer), volume);
    std::fill(buffer.begin(), buffer.end(), 99.0f);
    const auto second = sampler.sample_volume(context, std::span<float>(buffer), volume);
    if (!check(!first && !second && buffer[0] == 0.0f && buffer[1] == 1.0f && input->calls == 2,
               "cached volume")) {
      return 1;
    }
  }

  // 6. clear_caches drops the scalar result at the same position.
  {
    const auto input = std::make_shared<SequenceSampler>();
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    auto context = dc::SamplerContext::cached();
    const auto first = sampler.sample_value(context, {7, 8, 9});
    const auto second = sampler.sample_value(context, {7, 8, 9});
    context.clear_caches();
    const auto third = sampler.sample_value(context, {7, 8, 9});
    if (!check(first.value && *first.value == 1.0f && second.value && *second.value == 1.0f &&
               third.value && *third.value == 2.0f && input->calls == 2,
               "clear caches")) {
      return 1;
    }
  }

  // 7. Re-entering the same cache id fails, then the active flag is released.
  {
    const auto probe = std::make_shared<RecursiveProbe>();
    auto made = dc::CachingDensitySampler::make(0, probe);
    const auto sampler = std::make_shared<dc::CachingDensitySampler>(std::move(*made.value));
    probe->target = sampler;
    auto context = dc::SamplerContext::cached();
    const auto failed = sampler->sample_value(context, {0, 0, 0});
    probe->recurse = false;
    const auto retried = sampler->sample_value(context, {0, 0, 0});
    if (!check(!failed.ok() && failed.error && failed.error->kind == dc::SampleErrorKind::RecursiveCache &&
               retried.ok() && retried.value && *retried.value == 42.0f,
               "recursive cache")) {
      return 1;
    }
  }

  // 8. A longer-than-volume buffer is rejected before the child is called.
  {
    const auto input = std::make_shared<CounterSampler>(1.0f);
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    auto context = dc::SamplerContext::cached();
    const auto volume_result = dc::DensityVolume::make({2, 1, 1}, {0, 0, 0}, {1, 1, 1});
    std::vector<float> buffer(3, 0.0f);
    const auto error = sampler.sample_volume(context, std::span<float>(buffer), *volume_result.value);
    if (!check(error && error->kind == dc::SampleErrorKind::ExactBufferSizeRequired && input->calls == 0,
               "exact buffer")) {
      return 1;
    }
  }

  // 9 and 10. A failed child leaves the caller's buffer alone; the cached
  // partial (zero-filled) buffer is what the next volume request observes.
  {
    const auto input = std::make_shared<FailingOnce>();
    auto made = dc::CachingDensitySampler::make(0, input);
    auto sampler = std::move(*made.value);
    const auto volume_result = dc::DensityVolume::make({2, 1, 1}, {0, 0, 0}, {1, 1, 1});
    const auto volume = *volume_result.value;
    auto context = dc::SamplerContext::cached();
    std::vector<float> buffer{19.0f, 19.0f};
    const auto first = sampler.sample_volume(context, std::span<float>(buffer), volume);
    if (!check(first && first->kind == dc::SampleErrorKind::ZeroGradientPeriod && buffer[0] == 19.0f &&
               buffer[1] == 19.0f,
               "failed volume leaves buffer")) {
      return 1;
    }
    const auto second = sampler.sample_volume(context, std::span<float>(buffer), volume);
    const bool cached_partial = !second && buffer[0] == 7.0f && buffer[1] == 0.0f;
    context.clear_caches();
    std::fill(buffer.begin(), buffer.end(), 19.0f);
    const auto third = sampler.sample_volume(context, std::span<float>(buffer), volume);
    if (!check(cached_partial && !third && buffer[0] == 9.0f && buffer[1] == 9.0f,
               "failed volume cached partial")) {
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
