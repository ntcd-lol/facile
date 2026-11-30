#include "facile/core/noise_stack.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <span>

namespace {

using facile::core::DensityError;
using facile::core::DensityVolume;
using facile::core::NanRange;
using facile::core::Noise;
using facile::core::NoiseStack;

// Deterministic sampler: get2 = x + 2z, get3 = x + 2y + 3z.
class LinearNoise final : public Noise {
public:
  explicit LinearNoise(std::array<float, 2> bounds = {-1.0f, 1.0f}) : bounds_(bounds) {}

  [[nodiscard]] std::array<float, 2> range() const override { return bounds_; }
  [[nodiscard]] float get2(double x, double z) const override {
    return static_cast<float>(x + 2.0 * z);
  }
  [[nodiscard]] float get3(double x, double y, double z) const override {
    return static_cast<float>(x + 2.0 * y + 3.0 * z);
  }

private:
  std::array<float, 2> bounds_;
};

class BrokenNoise final : public Noise {
public:
  [[nodiscard]] std::array<float, 2> range() const override { throw NanRange{}; }
  [[nodiscard]] float get2(double, double) const override { return 0.0f; }
  [[nodiscard]] float get3(double, double, double) const override { return 0.0f; }
};

// Records the mask handed down by the stack instead of sampling every Y.
class MaskNoise final : public Noise {
public:
  [[nodiscard]] std::array<float, 2> range() const override { return {-1.0f, 1.0f}; }
  [[nodiscard]] float get2(double, double) const override { return 0.0f; }
  [[nodiscard]] float get3(double, double, double) const override { return 0.0f; }

  [[nodiscard]] facile::core::NoiseDensityResult add_to_needed(
      std::span<float> buffer, const DensityVolume& volume, double, double, float amplitude,
      std::span<const std::uint64_t> needed) const override {
    if (buffer.size() < volume.size()) return DensityError::BufferTooShort;
    const auto sizes = volume.sizes();
    for (std::size_t z = 0; z < sizes[2]; ++z) {
      for (std::size_t x = 0; x < sizes[0]; ++x) {
        const std::uint64_t mask = needed[x + z * sizes[0]];
        for (std::size_t y = 0; y < sizes[1]; ++y) {
          if (((mask >> y) & 1u) != 0) {
            buffer[(x + z * sizes[0]) * sizes[1] + y] += amplitude;
          }
        }
      }
    }
    return std::nullopt;
  }
};

bool bits_equal(float a, float b) {
  return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

} // namespace

int main() {
  // 1. An empty stack has a zero range and samples zero.
  {
    const NoiseStack empty = NoiseStack::builder().build();
    if (empty.range() != std::array<float, 2>{0.0f, 0.0f} || empty.get2(1.0, 2.0) != 0.0f ||
        empty.get3(1.0, 2.0, 3.0) != 0.0f) {
      std::cerr << "empty stack\n";
      return 1;
    }
  }

  // 2. One layer scales coordinates by frequency and results by amplitude.
  const NoiseStack single = NoiseStack::builder()
                                .add(std::make_shared<LinearNoise>(), 2.0, 0.5f)
                                .build();
  if (single.get2(1.0, 0.5) != 2.0f || single.get3(1.0, 2.0, 3.0) != 14.0f) {
    std::cerr << "single layer samples\n";
    return 1;
  }

  // 3. Layers are summed in order; a negative amplitude reverses its interval.
  const NoiseStack two = NoiseStack::builder()
                             .add(std::make_shared<LinearNoise>(), 2.0, 0.5f)
                             .add(std::make_shared<LinearNoise>(), 0.25, -2.0f)
                             .build();
  // [-1, 1] * 0.5 = [-0.5, 0.5]; [-1, 1] * -2 = [-2, 2] (bounds are reordered).
  if (two.get3(1.0, 2.0, 3.0) != 7.0f ||
      two.range() != std::array<float, 2>{-2.5f, 2.5f}) {
    std::cerr << "two layers\n";
    return 1;
  }

  // 4. add_stack flattens frequencies and amplitudes and shares the samplers.
  {
    auto flattened = NoiseStack::builder();
    flattened.add_stack(two, 3.0, 4.0);
    const NoiseStack flat = flattened.build();
    if (flat.layers().size() != 2 || flat.layers()[0].frequency != 6.0 ||
        !bits_equal(flat.layers()[0].amplitude, 2.0f) || flat.layers()[1].frequency != 0.75 ||
        !bits_equal(flat.layers()[1].amplitude, -8.0f) ||
        flat.get3(1.0, 2.0, 3.0) != 84.0f ||
        flat.get_layer(0)->get() != two.get_layer(0)->get() || flat.get_layer(2) != nullptr) {
      std::cerr << "flattened stack\n";
      return 1;
    }
  }

  // 5. Zero times infinity is +0 in a range, but infinity times a zero sample is NaN.
  {
    const NoiseStack zero = NoiseStack::builder()
                                .add(std::make_shared<LinearNoise>(), 1.0, 0.0f)
                                .build();
    const NoiseStack nested = NoiseStack::builder()
                                  .add(std::make_shared<NoiseStack>(zero), 1.0,
                                       std::numeric_limits<float>::infinity())
                                  .build();
    if (nested.range() != std::array<float, 2>{0.0f, 0.0f} ||
        !std::isnan(nested.get3(1.0, 2.0, 3.0))) {
      std::cerr << "zero amplitude semantics\n";
      return 1;
    }
  }

  // 6. NaN bounds poison the cached range without failing the build.
  {
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const NoiseStack poisoned =
        NoiseStack::builder()
            .add(std::make_shared<LinearNoise>(std::array<float, 2>{nan, 1.0f}), 1.0, 1.0f)
            .build();
    if (!std::isnan(poisoned.range()[0]) || !std::isnan(poisoned.range()[1])) {
      std::cerr << "NaN bounds\n";
      return 1;
    }
  }

  // 7. A NaN amplitude or a failing sampler range is NanRange.
  {
    bool nan_amplitude = false;
    bool broken_range = false;
    try {
      (void)NoiseStack::builder()
          .add(std::make_shared<LinearNoise>(), 1.0, std::numeric_limits<float>::quiet_NaN())
          .build();
    } catch (const NanRange&) {
      nan_amplitude = true;
    }
    try {
      (void)NoiseStack::builder().add(std::make_shared<BrokenNoise>(), 1.0, 1.0f).build();
    } catch (const NanRange&) {
      broken_range = true;
    }
    if (!nan_amplitude || !broken_range) {
      std::cerr << "NanRange propagation\n";
      return 1;
    }
  }

  // 8. Bulk traversal writes in Z/X/Y order and leaves the tail untouched.
  {
    const DensityVolume volume({2, 2, 1}, {0, 0, 0}, {1, 1, 1});
    std::array<float, 5> buffer{1.0f, 1.0f, 1.0f, 1.0f, 99.0f};
    const auto error = single.add_to_volume(buffer, volume, 1.0, 1.0, 1.0f);
    if (error || buffer != std::array<float, 5>{1.0f, 3.0f, 2.0f, 4.0f, 99.0f}) {
      std::cerr << "bulk accumulation\n";
      return 1;
    }

    // 9. A short buffer is rejected before any write.
    const auto short_error =
        single.add_to_volume(std::span<float>(buffer.data(), 3), volume, 1.0, 1.0, 1.0f);
    if (short_error != DensityError::BufferTooShort ||
        buffer != std::array<float, 5>{1.0f, 3.0f, 2.0f, 4.0f, 99.0f}) {
      std::cerr << "short buffer\n";
      return 1;
    }
  }

  // 10. add_to_needed forwards the column masks to each layer.
  {
    const DensityVolume volume({1, 2, 1}, {0, 0, 0}, {1, 1, 1});
    const NoiseStack masked = NoiseStack::builder()
                                  .add(std::make_shared<MaskNoise>(), 1.0, 2.0f)
                                  .build();
    std::array<float, 2> buffer{1.0f, 1.0f};
    const std::array<std::uint64_t, 1> needed{0b10};
    const auto error = masked.add_to_needed(buffer, volume, 1.0, 1.0, 3.0f,
                                            std::span<const std::uint64_t>(needed.data(), needed.size()));
    if (error || buffer != std::array<float, 2>{1.0f, 7.0f}) {
      std::cerr << "needed mask\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
