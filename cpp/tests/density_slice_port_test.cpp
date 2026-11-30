#include "facile/core/density_slice.hpp"

#include <algorithm>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

namespace fc = facile::core;

namespace {

bool matches(const std::vector<float>& actual, std::initializer_list<float> expected) {
  return actual.size() == expected.size() &&
         std::equal(actual.begin(), actual.end(), expected.begin());
}

struct FormulaSampler final : fc::DensitySampler {
  mutable std::size_t calls = 0;

  fc::DensityResult<float> sample_value(fc::SamplerContext&,
                                        std::array<std::int32_t, 3> position) const override {
    ++calls;
    const auto value = position[0] + 2 * position[1] + 3 * position[2];
    return {static_cast<float>(value), std::nullopt};
  }
};

struct TailSampler final : fc::DensitySampler {
  mutable std::size_t calls = 0;

  fc::DensityResult<float> sample_value(fc::SamplerContext&,
                                        std::array<std::int32_t, 3>) const override {
    return {0.0f, std::nullopt};
  }

  std::optional<fc::SampleError> sample_volume(fc::SamplerContext&, std::vector<float>& buffer,
                                               const fc::DensityVolume& volume) const override {
    ++calls;
    if (auto error = fc::check_buffer(buffer, volume)) return error;
    for (std::size_t i = 0; i < volume.size(); ++i) {
      buffer[i] = 100.0f + static_cast<float>(i);
    }
    // Rust delegates unchanged slices; a child that writes past volume.size()
    // must still be observed doing so.
    if (buffer.size() > volume.size()) buffer[volume.size()] = -777.0f;
    return std::nullopt;
  }
};

}  // namespace

int main() {
  const auto fail = [](const char* message) {
    std::cerr << message << '\n';
    return 1;
  };

  // 1. Variant coordinates.
  {
    const auto x = fc::SliceAxes{fc::SliceAxes::X{5}}.coordinates();
    const auto y = fc::SliceAxes{fc::SliceAxes::Y{7}}.coordinates();
    const auto z = fc::SliceAxes{fc::SliceAxes::Z{9}}.coordinates();
    const auto xz = fc::SliceAxes{fc::SliceAxes::Xz{4, 6}}.coordinates();
    const bool correct = x[0] && *x[0] == 5 && !x[1] && !x[2] &&
                         !y[0] && y[1] && *y[1] == 7 && !y[2] &&
                         !z[0] && !z[1] && z[2] && *z[2] == 9 &&
                         xz[0] && *xz[0] == 4 && !xz[1] && xz[2] && *xz[2] == 6;
    if (!correct) return fail("slice axes coordinates");
  }

  // 2. sample_value overwrites only fixed axes: p = (1,2,3), f = x + 2y + 3z.
  {
    auto input = std::make_shared<FormulaSampler>();
    fc::SamplerContext context;
    const fc::SliceSampler x(input, fc::SliceAxes{fc::SliceAxes::X{5}});
    const fc::SliceSampler y(input, fc::SliceAxes{fc::SliceAxes::Y{7}});
    const fc::SliceSampler z(input, fc::SliceAxes{fc::SliceAxes::Z{9}});
    const fc::SliceSampler xz(input, fc::SliceAxes{fc::SliceAxes::Xz{4, 6}});
    const std::array<std::int32_t, 3> position{1, 2, 3};
    const auto rx = x.sample_value(context, position);
    const auto ry = y.sample_value(context, position);
    const auto rz = z.sample_value(context, position);
    const auto rxz = xz.sample_value(context, position);
    if (!(rx.ok() && rx.value && *rx.value == 18.0f &&
          ry.ok() && ry.value && *ry.value == 24.0f &&
          rz.ok() && rz.value && *rz.value == 32.0f &&
          rxz.ok() && rxz.value && *rxz.value == 26.0f)) {
      return fail("slice sample_value");
    }
  }

  // 3. X-fixed volume spread: duplicate each sampled X column across both Xs.
  {
    auto input = std::make_shared<FormulaSampler>();
    const fc::SliceSampler slice(input, fc::SliceAxes{fc::SliceAxes::X{11}});
    auto volume = fc::DensityVolume::create({2, 3, 2}, {10, 20, 30}, {1, 1, 1});
    if (!volume.value) return fail("x-fixed volume");
    fc::SamplerContext context;
    std::vector<float> buffer(volume.value->size(), -1.0f);
    const auto error = slice.sample_volume(context, buffer, *volume.value);
    if (!(!error && matches(buffer, {141, 143, 145, 141, 143, 145,
                                     144, 146, 148, 144, 146, 148}))) {
      return fail("x-fixed spread");
    }
  }

  // 4. Y-fixed volume spread: fill every Y column with the plane value.
  {
    auto input = std::make_shared<FormulaSampler>();
    const fc::SliceSampler slice(input, fc::SliceAxes{fc::SliceAxes::Y{25}});
    auto volume = fc::DensityVolume::create({2, 3, 2}, {10, 20, 30}, {1, 1, 1});
    if (!volume.value) return fail("y-fixed volume");
    fc::SamplerContext context;
    std::vector<float> buffer(volume.value->size(), -1.0f);
    const auto error = slice.sample_volume(context, buffer, *volume.value);
    if (!(!error && matches(buffer, {150, 150, 150, 151, 151, 151,
                                     153, 153, 153, 154, 154, 154}))) {
      return fail("y-fixed spread");
    }
  }

  // 5. Plane cache: same X/Z lattice and Y coordinate, different Y extent/step.
  {
    auto input = std::make_shared<FormulaSampler>();
    const fc::SliceSampler slice(input, fc::SliceAxes{fc::SliceAxes::Y{25}});
    auto context = fc::SamplerContext::with_planes();
    auto first = fc::DensityVolume::create({2, 3, 2}, {10, 20, 30}, {1, 1, 1});
    auto second = fc::DensityVolume::create({2, 5, 2}, {10, 25, 30}, {1, 3, 1});
    if (!first.value || !second.value) return fail("plane volumes");
    std::vector<float> first_buffer(first.value->size(), -1.0f);
    std::vector<float> second_buffer(second.value->size(), -1.0f);
    const auto first_error = slice.sample_volume(context, first_buffer, *first.value);
    const auto after_first = input->calls;
    const auto second_error = slice.sample_volume(context, second_buffer, *second.value);
    if (!(!first_error && after_first == 4 && !second_error && input->calls == 4 &&
          matches(second_buffer, {150, 150, 150, 150, 150, 151, 151, 151, 151, 151,
                                  153, 153, 153, 153, 153, 154, 154, 154, 154, 154}))) {
      return fail("plane cache");
    }
  }

  // 6. An unchanged slice delegates, retaining the child's tail write.
  {
    auto input = std::make_shared<TailSampler>();
    const fc::SliceSampler slice(input, fc::SliceAxes{fc::SliceAxes::X{4}});
    auto volume = fc::DensityVolume::create({1, 2, 1}, {4, 10, 7}, {1, 1, 1});
    if (!volume.value) return fail("delegate volume");
    fc::SamplerContext context;
    std::vector<float> buffer(3, -1.0f);
    const auto error = slice.sample_volume(context, buffer, *volume.value);
    if (!(!error && matches(buffer, {100.0f, 101.0f, -777.0f}) && input->calls == 1)) {
      return fail("unchanged slice delegation");
    }
  }

  // 7. A short buffer is rejected before any child call or write.
  {
    auto input = std::make_shared<TailSampler>();
    const fc::SliceSampler slice(input, fc::SliceAxes{fc::SliceAxes::X{4}});
    auto volume = fc::DensityVolume::create({1, 2, 1}, {4, 10, 7}, {1, 1, 1});
    if (!volume.value) return fail("short volume");
    fc::SamplerContext context;
    std::vector<float> buffer(1, -42.0f);
    const auto error = slice.sample_volume(context, buffer, *volume.value);
    if (!(error && *error == fc::SampleError(fc::DensityError::BufferTooShort) &&
          buffer[0] == -42.0f && input->calls == 0)) {
      return fail("short buffer");
    }
  }

  std::cout << "ok\n";
  return 0;
}
