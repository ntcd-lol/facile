#include "facile/core/density_spline.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

int main() {
  using namespace facile::core;

  const auto fail = [](const char* message) {
    std::cerr << message << '\n';
    return 1;
  };

  struct Constant final : SplineDensitySampler {
    explicit Constant(float v) : value(v) {}
    [[nodiscard]] SplineResult<float, SplineSampleError> sample_value(
        SplineContext&, std::array<std::int32_t, 3>) const override {
      return SplineResult<float, SplineSampleError>::ok(value);
    }
    float value;
  };

  struct NanThenZero final : SplineDensitySampler {
    [[nodiscard]] SplineResult<float, SplineSampleError> sample_value(
        SplineContext&, std::array<std::int32_t, 3>) const override {
      const float value = calls++ == 0 ? std::numeric_limits<float>::quiet_NaN() : 0.0f;
      return SplineResult<float, SplineSampleError>::ok(value);
    }
    mutable int calls = 0;
  };

  struct XCoordinate final : SplineDensitySampler {
    [[nodiscard]] SplineResult<float, SplineSampleError> sample_value(
        SplineContext&, std::array<std::int32_t, 3> position) const override {
      return SplineResult<float, SplineSampleError>::ok(static_cast<float>(position[0]));
    }
    [[nodiscard]] std::optional<SplineSampleError> sample_volume(
        SplineContext&, std::vector<float>& output, SplineVolume volume) const override {
      ++bulk_calls;
      for (std::size_t z = 0; z < volume.sizes[2]; ++z) {
        for (std::size_t x = 0; x < volume.sizes[0]; ++x) {
          for (std::size_t y = 0; y < volume.sizes[1]; ++y) {
            const std::size_t index = (x + z * volume.sizes[0]) * volume.sizes[1] + y;
            output[index] = static_cast<float>(volume.coordinate(0, x));
          }
        }
      }
      return std::nullopt;
    }
    mutable int bulk_calls = 0;
  };

  // Interior and both extrapolation endpoints of a multipoint spline.
  {
    auto built = CubicSpline<>::multipoint(
        0, {SplinePoint<>{-1.0f, CubicSpline<>::constant(2.0f), 0.0f},
            SplinePoint<>{1.0f, CubicSpline<>::constant(4.0f), 0.0f}});
    if (built.is_err()) return fail("build");
    float input = 0.0f;
    auto coordinate = [&](std::size_t) -> SplineResult<float, SplineSampleError> {
      return SplineResult<float, SplineSampleError>::ok(input);
    };

    auto mid = built.value->sample<SplineSampleError>(coordinate);
    if (mid.is_err() || *mid.value != 3.0f) return fail("midpoint");

    input = -3.0f;
    auto below = built.value->sample<SplineSampleError>(coordinate);
    if (below.is_err() || *below.value != 2.0f) return fail("left endpoint");

    input = 3.0f;
    auto above = built.value->sample<SplineSampleError>(coordinate);
    if (above.is_err() || *above.value != 4.0f) return fail("right endpoint");
  }

  // Cubic correction with opposing tangents: 0.25 * 4 at alpha 0.5 and 0.25.
  auto hermite_built = CubicSpline<>::multipoint(
      0, {SplinePoint<>{0.0f, CubicSpline<>::constant(0.0f), 2.0f},
          SplinePoint<>{2.0f, CubicSpline<>::constant(0.0f), -2.0f}});
  if (hermite_built.is_err()) return fail("build hermite");
  float input = 1.0f;
  auto coordinate = [&](std::size_t) -> SplineResult<float, SplineSampleError> {
    return SplineResult<float, SplineSampleError>::ok(input);
  };
  {
    auto mid = hermite_built.value->sample<SplineSampleError>(coordinate);
    if (mid.is_err() || *mid.value != 1.0f) return fail("hermite midpoint");

    input = 0.5f;
    auto quarter = hermite_built.value->sample<SplineSampleError>(coordinate);
    if (quarter.is_err() || *quarter.value != 0.75f) return fail("hermite quarter");
  }

  // The node ranges pin the minimum at 0; the opposing tangents raise the
  // conservative upper bound to 1, matching Rust's range analysis.
  {
    auto interval = SplineInterval::create(0.5f, 1.5f);
    if (interval.is_err()) return fail("interval");
    auto lookup = [&](std::size_t) -> SplineInterval { return *interval.value; };
    auto range = hermite_built.value->range(lookup);
    if (range.is_err() || range.value->min() != 0.0f || range.value->max() != 1.0f)
      return fail("range");
  }

  // Both nested points use coordinate 1; compilation maps it to one slot.
  const CubicSpline<> inner = CubicSpline<>::from_node(std::make_shared<MultipointSpline<>>(
      std::size_t{1},
      std::vector<SplinePoint<>>{SplinePoint<>{0.0f, CubicSpline<>::constant(7.0f), 0.0f}}, 1));
  const CubicSpline<> nested = CubicSpline<>::from_node(std::make_shared<MultipointSpline<>>(
      std::size_t{1},
      std::vector<SplinePoint<>>{SplinePoint<>{-1.0f, inner, 0.0f}, SplinePoint<>{1.0f, inner, 0.0f}},
      2));
  std::vector<std::shared_ptr<SplineDensitySampler>> inputs{
      std::make_shared<Constant>(99.0f), std::make_shared<Constant>(0.0f)};
  auto compiled = SplineSampler::create(nested, inputs);
  if (compiled.is_err() || compiled.value->coordinate_count() != 1) return fail("coordinate dedup");
  SplineContext context;
  auto nested_value = compiled.value->sample_value(context, {0, 0, 0});
  if (nested_value.is_err() || *nested_value.value != 7.0f) return fail("nested sample");

  {
    auto missing = SplineSampler::create(nested, {});
    if (missing.is_err() == false || *missing.error != SplineError::MissingCoordinate)
      return fail("missing coordinate");
  }

  // A NaN scalar result is retried on the next use of the same coordinate.
  {
    auto retry = std::make_shared<NanThenZero>();
    std::vector<std::shared_ptr<SplineDensitySampler>> retry_inputs{
        std::make_shared<Constant>(99.0f), retry};
    auto sampler = SplineSampler::create(nested, retry_inputs);
    if (sampler.is_err()) return fail("build retry sampler");
    SplineContext retry_context;
    auto value = sampler.value->sample_value(retry_context, {0, 0, 0});
    if (value.is_err() || *value.value != 7.0f || retry->calls != 2) return fail("nan retry");
  }

  // Bulk path samples each coordinate once and fills the volume in ZXY order.
  {
    auto built_volume = CubicSpline<>::multipoint(
        0, {SplinePoint<>{0.0f, CubicSpline<>::constant(10.0f), 0.0f},
            SplinePoint<>{1.0f, CubicSpline<>::constant(20.0f), 0.0f}});
    if (built_volume.is_err()) return fail("build volume");
    auto x = std::make_shared<XCoordinate>();
    std::vector<std::shared_ptr<SplineDensitySampler>> volume_inputs{x};
    auto sampler = SplineSampler::create(*built_volume.value, volume_inputs);
    if (sampler.is_err()) return fail("build volume sampler");
    auto volume = SplineVolume::create({2, 1, 1}, {0, 0, 0}, {1, 1, 1});
    if (volume.is_err()) return fail("volume");
    std::vector<float> output(2, 19.0f);
    auto error = sampler.value->sample_volume(context, output, *volume.value);
    if (error || output[0] != 10.0f || output[1] != 20.0f || x->bulk_calls != 1)
      return fail("volume output");
  }

  std::cout << "ok\n";
  return 0;
}
