#include "facile/core/terrain_density.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <variant>
#include <vector>

#define CHECK(condition, message)                                                                  \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::cerr << (message) << '\n';                                                              \
      return 1;                                                                                    \
    }                                                                                              \
  } while (false)

namespace {

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

facile::core::terrain::Volume::Coordinates coord(std::int32_t x, std::int32_t y, std::int32_t z) {
  return {x, y, z};
}

struct DensityTrace : facile::core::terrain::Sampler {
  mutable std::vector<facile::core::terrain::Volume::Coordinates> visited;

  Value sample_value(facile::core::terrain::SamplerContext&,
                     facile::core::terrain::Volume::Coordinates p) const override {
    visited.push_back(p);
    if (p[1] == 12)
      return std::numeric_limits<float>::quiet_NaN();
    if (p[1] == 8)
      return -0.0F;
    return 1.0F;
  }
};

} // namespace

int main() {
  using namespace facile::core;
  using namespace facile::core::terrain;

  {
    LegacyRandom random(0);
    const auto created = create_blended_fbm(random, -15, 1.0, 1.0);
    CHECK(std::holds_alternative<NoiseStack>(created), "blended fbm build");
    const auto& stack = std::get<NoiseStack>(created);

    const auto range = std::get<std::array<float, 2>>(stack.range());
    CHECK(bits(range[0]) == 3221226496u && bits(range[1]) == 1073742848u, "blended fbm range");
    CHECK(stack.layers().size() == 16, "blended fbm layer count");

    static constexpr std::array<std::uint64_t, 16> kFrequencies{
        4607182418800017408ULL, 4602678819172646912ULL, 4598175219545276416ULL,
        4593671619917905920ULL, 4589168020290535424ULL, 4584664420663164928ULL,
        4580160821035794432ULL, 4575657221408423936ULL, 4571153621781053440ULL,
        4566650022153682944ULL, 4562146422526312448ULL, 4557642822898941952ULL,
        4553139223271571456ULL, 4548635623644200960ULL, 4544132024016830464ULL,
        4539628424389459968ULL,
    };
    static constexpr std::array<std::uint32_t, 16> kAmplitudes{
        931135616u,  939524224u,  947912832u,  956301440u,  964690048u,  973078656u,
        981467264u,  989855872u,  998244480u,  1006633088u, 1015021696u, 1023410304u,
        1031798912u, 1040187520u, 1048576128u, 1056964736u,
    };
    static constexpr std::array<std::uint32_t, 16> kSamples{
        1036174160u, 1059052372u, 1041380598u, 1057944753u, 1047964752u, 3213112934u,
        1042479576u, 3203394914u, 3191158065u, 3196937648u, 1058337424u, 3198683780u,
        3204573712u, 1030712350u, 1048771064u, 1030023908u,
    };
    bool layers_ok = true;
    for (std::size_t i = 0; i < stack.layers().size(); ++i) {
      const auto& layer = stack.layers()[i];
      layers_ok &= std::bit_cast<std::uint64_t>(layer.frequency) == kFrequencies[i];
      layers_ok &= bits(layer.amplitude) == kAmplitudes[i];
      layers_ok &= bits(layer.noise->get3(-17.25, 64.125, 32.5)) == kSamples[i];
    }
    CHECK(layers_ok, "blended fbm layers match the Rust oracle");

    const std::array<std::array<double, 3>, 4> points{{
        {0.0, 0.0, 0.0},
        {-17.25, 64.125, 32.5},
        {3e7, -64.0, -3e7},
        {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
         std::numeric_limits<double>::infinity()},
    }};
    static constexpr std::array<std::uint32_t, 4> kGet2{1050704984u, 1050699086u, 1040949341u,
                                                        2143289344u};
    static constexpr std::array<std::uint32_t, 4> kGet3{1050704984u, 1050598804u, 1056412873u,
                                                        2143289344u};
    bool queries_ok = true;
    for (std::size_t i = 0; i < points.size(); ++i) {
      const float value2 = stack.get2(points[i][0], points[i][2]);
      const float value3 = stack.get3(points[i][0], points[i][1], points[i][2]);
      queries_ok &= i == 3 ? (std::isnan(value2) && std::isnan(value3))
                           : (bits(value2) == kGet2[i] && bits(value3) == kGet3[i]);
    }
    CHECK(queries_ok, "blended fbm point samples match the Rust oracle");

    const auto volume_result = Volume::create({2, 5, 2}, {-17, -64, 32}, {4, 1, 4});
    CHECK(std::holds_alternative<Volume>(volume_result), "volume creation");
    const Volume& volume = std::get<Volume>(volume_result);
    std::array<float, 22> buffer{};
    for (std::size_t i = 0; i < buffer.size(); ++i) {
      buffer[i] = static_cast<float>(static_cast<float>(i) - 10.0F) * 0.125F;
    }
    const auto error = stack.add_to_volume(buffer, volume, 0.125, 0.25, -0.5F);
    static constexpr std::array<std::uint32_t, 22> kCells{
        3216077357u, 3215028734u, 3213980140u, 3212931573u, 3210928971u, 3208832190u,
        3206734952u, 3204637782u, 3200633002u, 3196438362u, 3188428827u, 3157848328u,
        1038672451u, 1047818514u, 1052391864u, 1056585557u, 1058872275u, 1060969420u,
        1063066566u, 1065163867u, 1067450368u, 1068498944u,
    };
    bool cells_ok = !error;
    for (std::size_t i = 0; i < buffer.size(); ++i)
      cells_ok &= bits(buffer[i]) == kCells[i];
    CHECK(cells_ok, "blended fbm volume samples match the Rust oracle");
    CHECK(random.next_long() == 6916802886986171058LL, "parent random stream position");
  }

  {
    LegacyRandom random(0);
    LegacyRandom expected(0);
    CHECK(std::holds_alternative<NoiseBuildError>(
              create_blended_fbm(random, std::numeric_limits<std::int32_t>::min(), 1.0, 1.0)) &&
              std::holds_alternative<NoiseBuildError>(create_blended_fbm(random, 1, 1.0, 1.0)) &&
              random.next_long() == expected.next_long(),
          "work bounds reject before consuming randomness");
  }

  {
    auto trace = std::make_shared<DensityTrace>();
    SamplerPtr density = trace;
    SamplerPtr upper = std::make_shared<ConstantSampler>(14.0F);
    const auto search_result = FindTopSurfaceSampler::create(density, upper, -64, 4);
    CHECK(std::holds_alternative<FindTopSurfaceSampler>(search_result), "surface constructor");
    const FindTopSurfaceSampler& search = std::get<FindTopSurfaceSampler>(search_result);
    SamplerContext context;
    const auto value = search.sample_value(context, {7, 1000, -9});
    CHECK(std::holds_alternative<float>(value) && std::get<float>(value) == 4.0F,
          "descending surface search");
    const std::array<Volume::Coordinates, 3> expected_visits{
        {coord(7, 12, -9), coord(7, 8, -9), coord(7, 4, -9)}};
    bool visits_ok = trace->visited.size() == expected_visits.size();
    for (std::size_t i = 0; visits_ok && i < expected_visits.size(); ++i) {
      visits_ok &= trace->visited[i] == expected_visits[i];
    }
    CHECK(visits_ok, "surface search visits descending cell boundaries");

    trace->visited.clear();
    SamplerPtr low_upper = std::make_shared<ConstantSampler>(-63.0F);
    const auto shortcut = FindTopSurfaceSampler::create(density, low_upper, -64, 8);
    const auto shortcut_value =
        std::get<FindTopSurfaceSampler>(shortcut).sample_value(context, {0, 0, 0});
    CHECK(std::get<float>(shortcut_value) == -64.0F && trace->visited.empty(),
          "upper bound below lower bound skips sampling");

    const auto invalid = FindTopSurfaceSampler::create(density, upper, -64, 0);
    CHECK(std::holds_alternative<SampleError>(invalid) &&
              std::get<SampleError>(invalid) == SampleError::NonpositiveSteps,
          "nonpositive cell height");

    const auto sliced = compile_surface_search(density, upper, -64, 4);
    CHECK(std::holds_alternative<SamplerPtr>(sliced), "sliced surface compile");
    const auto sliced_value = std::get<SamplerPtr>(sliced)->sample_value(context, {7, 1000, -9});
    CHECK(std::get<float>(sliced_value) == 4.0F, "sliced surface fixes upper-bound Y");
  }

  std::cout << "ok\n";
  return 0;
}
