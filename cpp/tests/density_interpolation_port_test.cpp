#include "facile/core/density_interpolation.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <vector>

int main() {
  using namespace facile::core;

  const auto fail = [](const char* what) {
    std::cerr << "FAIL " << what << '\n';
    return 1;
  };
  const auto same = [](float a, float b) {
    return (std::isnan(a) && std::isnan(b)) ||
           std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
  };
  const auto same_vec = [&](const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (!same(a[i], b[i])) return false;
    }
    return true;
  };
  const auto floor_div = [](std::int32_t a, std::int32_t b) {
    const std::int64_t q = static_cast<std::int64_t>(a) / static_cast<std::int64_t>(b);
    const std::int64_t r = static_cast<std::int64_t>(a) % static_cast<std::int64_t>(b);
    return static_cast<std::int32_t>(q + ((r != 0 && ((r < 0) != (b < 0))) ? -1 : 0));
  };
  const auto floor_mod = [](std::int32_t a, std::int32_t b) {
    std::int64_t r = static_cast<std::int64_t>(a) % static_cast<std::int64_t>(b);
    if (r < 0) r += static_cast<std::int64_t>(b);
    return static_cast<std::int32_t>(r);
  };

  // The Rust test input: a distinct ordinary/subnormal/special float per block.
  struct LatticeSampler final : DensitySampler {
    static float value(std::array<std::int32_t, 3> p) {
      std::uint32_t hash = static_cast<std::uint32_t>(p[0]) * 0x9E3779B1u ^
                           static_cast<std::uint32_t>(p[1]) * 0x85EBCA77u ^
                           static_cast<std::uint32_t>(p[2]) * 0xC2B2AE3Du;
      hash ^= hash >> 15;
      hash *= 0x2C1B3C6Du;
      hash ^= hash >> 13;
      const float special[8] = {
          std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
          -std::numeric_limits<float>::infinity(), 0.0f, -0.0f, 1e-40f, -3e38f, 3e38f};
      const float scale[4] = {1.0f, 1e-3f, 1e30f, 3e-39f};
      if (hash % 23u == 0) return special[(hash >> 5) % 8];
      return (static_cast<float>(hash >> 8) / static_cast<float>(1u << 24) - 0.5f) *
             scale[(hash >> 3) % 4];
    }
    DensityResult<float> sample_value(SamplerContext&, std::array<std::int32_t, 3> p) const override {
      return DensityResult<float>::ok(value(p));
    }
    std::optional<std::vector<std::shared_ptr<const DensitySampler>>> pointwise_inputs() const override {
      return std::vector<std::shared_ptr<const DensitySampler>>{};
    }
  };
  struct PoisonSampler final : DensitySampler {
    explicit PoisonSampler(float value) : value_(value) {}
    DensityResult<float> sample_value(SamplerContext&, std::array<std::int32_t, 3>) const override {
      return DensityResult<float>::ok(value_);
    }
    std::optional<std::vector<std::shared_ptr<const DensitySampler>>> pointwise_inputs() const override {
      return std::vector<std::shared_ptr<const DensitySampler>>{};
    }
    float value_;
  };

  // Vanilla's InterpolatedFunction.Sampler.sampleWithBlockStep/fillCell, as in the
  // Rust parity test: an independent order of operations and corner selection.
  const auto vanilla = [&](std::int32_t cell_xz, std::int32_t cell_y, DensityVolume volume) {
    const std::array<std::int32_t, 3> size{cell_xz, cell_y, cell_xz};
    const float xz_inv = 1.0f / static_cast<float>(cell_xz);
    const float y_inv = 1.0f / static_cast<float>(cell_y);
    const auto min = volume.minimum();
    const auto max = volume.maximum();
    std::array<std::int32_t, 3> first{}, count{}, cells{};
    for (std::size_t i = 0; i < 3; ++i) {
      first[i] = floor_div(min[i], size[i]);
      count[i] = floor_div(max[i], size[i]) - first[i] + 1;
      cells[i] = count[i] + (floor_mod(max[i], size[i]) != 0 ? 1 : 0);
    }
    const auto lerp = [](float alpha, float a, float b) { return a + alpha * (b - a); };
    const auto corner = [&](std::int32_t x, std::int32_t y, std::int32_t z) {
      return LatticeSampler::value({(first[0] + x) * size[0], (first[1] + y) * size[1],
                                    (first[2] + z) * size[2]});
    };
    const auto sizes = volume.sizes();
    std::vector<float> output(volume.size(), std::numeric_limits<float>::quiet_NaN());
    for (std::int32_t cell_z = 0; cell_z < count[2]; ++cell_z) {
      const std::int32_t next_z = std::min(cell_z + 1, cells[2] - 1);
      for (std::int32_t cell_x = 0; cell_x < count[0]; ++cell_x) {
        const std::int32_t next_x = std::min(cell_x + 1, cells[0] - 1);
        for (std::int32_t cell_y_i = 0; cell_y_i < count[1]; ++cell_y_i) {
          const std::int32_t next_y = std::min(cell_y_i + 1, cells[1] - 1);
          const float v000 = corner(cell_x, cell_y_i, cell_z);
          const float v100 = corner(next_x, cell_y_i, cell_z);
          const float v010 = corner(cell_x, next_y, cell_z);
          const float v110 = corner(next_x, next_y, cell_z);
          const float v001 = corner(cell_x, cell_y_i, next_z);
          const float v101 = corner(next_x, cell_y_i, next_z);
          const float v011 = corner(cell_x, next_y, next_z);
          const float v111 = corner(next_x, next_y, next_z);
          const std::array<std::int32_t, 3> cell{cell_x, cell_y_i, cell_z};
          std::array<std::int32_t, 3> out{};
          for (std::size_t i = 0; i < 3; ++i)
            out[i] = (first[i] + cell[i]) * size[i] - min[i];
          std::array<std::int32_t, 3> lo{}, hi{};
          for (std::size_t i = 0; i < 3; ++i) {
            lo[i] = std::max(0, -out[i]);
            hi[i] = std::min(size[i], static_cast<std::int32_t>(sizes[i]) - out[i]) - 1;
          }
          for (std::int32_t z = lo[2]; z <= hi[2]; ++z) {
            const float alpha_z = static_cast<float>(z) * xz_inv;
            const float v00_ = lerp(alpha_z, v000, v001);
            const float v01_ = lerp(alpha_z, v010, v011);
            const float v10_ = lerp(alpha_z, v100, v101);
            const float v11_ = lerp(alpha_z, v110, v111);
            for (std::int32_t x = lo[0]; x <= hi[0]; ++x) {
              const float alpha_x = static_cast<float>(x) * xz_inv;
              const float v_0_ = lerp(alpha_x, v00_, v10_);
              const float v_1_ = lerp(alpha_x, v01_, v11_);
              const float step = (v_1_ - v_0_) * y_inv;
              float value = v_0_ + step * static_cast<float>(lo[1]);
              const auto index = volume.index({static_cast<std::size_t>(out[0] + x),
                                               static_cast<std::size_t>(out[1] + lo[1]),
                                               static_cast<std::size_t>(out[2] + z)});
              const std::size_t length = static_cast<std::size_t>(hi[1] - lo[1] + 1);
              for (std::size_t slot = *index; slot < *index + length; ++slot) {
                output[slot] = value;
                value += step;
              }
            }
          }
        }
      }
    }
    return output;
  };

  const auto lattice = std::make_shared<LatticeSampler>();

  // 1. Invalid cell sizes and a short output buffer are rejected before writing.
  {
    const auto bad_xz = InterpolatedSampler::make(lattice, 0, 8);
    const auto bad_y = InterpolatedSampler::make(lattice, 4, 0);
    const auto check_error = [](const DensityResult<InterpolatedSampler>& r) {
      return !r.has_value() && r.error && r.error->kind == SampleError::Kind::Volume &&
             r.error->volume == DensityError::NonpositiveSteps;
    };
    if (!check_error(bad_xz) || !check_error(bad_y)) return fail("nonpositive steps");
    auto made = InterpolatedSampler::make(lattice, 4, 8);
    if (!made) return fail("make");
    SamplerContext context;
    auto volume = *DensityVolume::make({4, 8, 4}, {0, 0, 0}, {1, 1, 1});
    std::vector<float> short_buffer(volume.size() - 1, 0.0f);
    const auto short_result = made->sample_volume(context, short_buffer, volume);
    if (short_result.has_value() || !short_result.error ||
        short_result.error->kind != SampleError::Kind::Volume ||
        short_result.error->volume != DensityError::BufferTooShort)
      return fail("short buffer");
  }

  auto made = InterpolatedSampler::make(lattice, 4, 8);
  if (!made) return fail("make");
  const InterpolatedSampler sampler = *made;
  const auto matches = [](const InterpolatedSampler& s, SamplerContext& context, DensityVolume volume,
                          const std::vector<float>& expected,
                          const decltype(same_vec)& same_values) {
    std::vector<float> output(volume.size(), 1.5f);
    const auto result = s.sample_volume(context, output, volume);
    return result.has_value() && same_values(output, expected);
  };

  // 2-3. Scalar queries: an exact lattice point and a hardcoded interpolated value.
  {
    SamplerContext context;
    const auto at_lattice = sampler.sample_value(context, {8, 16, 4});
    if (!at_lattice) return fail("scalar lattice result");
    // Lattice(8,16,4) bit pattern, computed from the Rust hash.
    if (!same(*at_lattice, std::bit_cast<float>(0x3e4c3144u))) return fail("scalar lattice");
    const auto interpolated = sampler.sample_value(context, {9, 18, 6});
    if (!interpolated) return fail("scalar interpolation result");
    if (!same(*interpolated, std::bit_cast<float>(0x6d97b308u))) return fail("scalar interpolation");
  }

  // 4-6. Block volumes: whole cells, a cut short top cell, and a misaligned cell.
  {
    SamplerContext context;
    auto volume = *DensityVolume::make({8, 8, 8}, {-8, 0, 8}, {1, 1, 1});
    if (!matches(sampler, context, volume, vanilla(4, 8, volume), same_vec)) return fail("whole cells");
  }
  {
    SamplerContext context;
    auto volume = *DensityVolume::make({16, 114, 16}, {0, -64, 0}, {1, 1, 1});
    if (!matches(sampler, context, volume, vanilla(4, 8, volume), same_vec)) return fail("cut short cell");
  }
  {
    SamplerContext context;
    auto volume = *DensityVolume::make({16, 16, 16}, {1, 0, 0}, {1, 1, 1});
    if (!matches(sampler, context, volume, vanilla(4, 8, volume), same_vec)) return fail("unaligned volume");
  }

  // 7. Strided volumes interpolate the full block bounding box, then pick samples.
  {
    SamplerContext context;
    auto volume = *DensityVolume::make({4, 3, 4}, {0, 0, 0}, {2, 2, 2});
    const auto sizes = volume.sizes();
    const auto steps = volume.steps();
    auto dense = *DensityVolume::make(
        {static_cast<std::int32_t>(sizes[0]) * steps[0], static_cast<std::int32_t>(sizes[1]) * steps[1],
         static_cast<std::int32_t>(sizes[2]) * steps[2]},
        volume.minimum(), {1, 1, 1});
    const auto dense_values = vanilla(4, 8, dense);
    std::vector<float> expected(volume.size(), 0.0f);
    for (std::size_t z = 0; z < sizes[2]; ++z) {
      for (std::size_t x = 0; x < sizes[0]; ++x) {
        for (std::size_t y = 0; y < sizes[1]; ++y) {
          const auto source = dense.index(
              {x * static_cast<std::size_t>(steps[0]), y * static_cast<std::size_t>(steps[1]),
               z * static_cast<std::size_t>(steps[2])});
          expected[(x + z * sizes[0]) * sizes[1] + y] = dense_values[*source];
        }
      }
    }
    if (!matches(sampler, context, volume, expected, same_vec)) return fail("strided volume");
  }

  // 8-9. Matching identity reuses captured lattice samples even with a poisoned
  // input; a different identity does not.
  {
    auto original = (*InterpolatedSampler::make(lattice, 4, 8)).with_identity(7, 9);
    auto aligned = *DensityVolume::make({2, 2, 2}, {0, 0, 0}, {4, 8, 4});
    auto block = *DensityVolume::make({4, 8, 4}, {0, 0, 0}, {1, 1, 1});
    auto capture = [&] {
      SamplerContext context;
      context.capture_lattice();
      std::vector<float> out(aligned.size(), 0.0f);
      if (!original.sample_volume(context, out, aligned)) return std::vector<LatticeSamples>{};
      return context.take_lattice_capture();
    };
    auto captured = capture();
    if (captured.size() != 1 || captured[0].values.size() != 8) return fail("lattice capture");

    const auto poison = std::make_shared<PoisonSampler>(99.0f);
    auto reuse = (*InterpolatedSampler::make(poison, 4, 8)).with_identity(7, 9);
    SamplerContext reuse_context;
    reuse_context.set_lattice(std::move(captured));
    if (!matches(reuse, reuse_context, block, vanilla(4, 8, block), same_vec))
      return fail("lattice reuse");

    auto mismatched = (*InterpolatedSampler::make(poison, 4, 8)).with_identity(8, 9);
    SamplerContext mismatch_context;
    mismatch_context.set_lattice(capture());
    std::vector<float> output(block.size(), 0.0f);
    if (!mismatched.sample_volume(mismatch_context, output, block)) return fail("identity mismatch result");
    for (float value : output) {
      if (!same(value, 99.0f)) return fail("identity mismatch");
    }
  }

  // 10. Sparse mode delegates an aligned strided volume to the input verbatim.
  {
    SamplerContext context;
    context.set_sparse(true);
    auto volume = *DensityVolume::make({2, 2, 2}, {8, 8, 8}, {4, 8, 4});
    std::vector<float> output(volume.size(), 0.0f);
    if (!sampler.sample_volume(context, output, volume)) return fail("sparse result");
    // Lattice(8,8,8) bit pattern.
    if (!same(output[0], std::bit_cast<float>(0x3e997538u))) return fail("sparse aligned");
  }

  std::cout << "ok\n";
  return 0;
}
