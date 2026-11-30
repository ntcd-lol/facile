#include "facile/core/noise_perlin.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <variant>

static std::uint32_t f32_bits(float value) {
  return std::bit_cast<std::uint32_t>(value);
}

static float f32_from_bits(std::uint32_t bits) {
  return std::bit_cast<float>(bits);
}

#define CHECK(condition, message)                                                                  \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::cerr << (message) << '\n';                                                              \
      return 1;                                                                                    \
    }                                                                                              \
  } while (false)

int main() {
  using namespace facile::core;

  LegacyRandom seed_zero(0);
  const PerlinNoise noise = PerlinNoise::create(seed_zero);

  // GradientTable's three offset draws and 256 permutation draws are consumed in order.
  CHECK(seed_zero.next_long() == -6819959017335327829LL, "seed 0 stream after table");

  {
    LegacyRandom seeded(1234);
    const PerlinNoise other = PerlinNoise::create(seeded);
    CHECK(f32_bits(noise.get3(0.0, 0.0, 0.0)) == 3183733582u &&
              f32_bits(noise.get3(0.25, 0.5, 0.75)) == 3165398476u &&
              f32_bits(noise.get2(12.5, -4.25)) == 1034308160u &&
              f32_bits(noise.get2(1000000000.25, -999999999.5)) == 3164983732u &&
              f32_bits(other.get3(1.5, -2.25, 3.75)) == 3180423676u,
          "sampling references");
  }

  {
    std::array<float, 3> derivative{0.0f, 0.0f, 0.0f};
    const float value = noise.noise_with_derivative(0.0, 0.0, 0.0, derivative);
    CHECK(f32_bits(value) == 3183733582u &&
              f32_bits(derivative[0]) == 3189117465u &&
              f32_bits(derivative[1]) == 3214556526u &&
              f32_bits(derivative[2]) == 1017326887u,
          "noise_with_derivative");
  }

  {
    LegacyRandom seeded(0);
    const SmearedPerlinNoise smeared = SmearedPerlinNoise::create(seeded, 0.125);
    const auto range = smeared.range();
    LegacyRandom nan_seed(0);
    const SmearedPerlinNoise invalid = SmearedPerlinNoise::create(
        nan_seed, std::numeric_limits<double>::quiet_NaN());
    CHECK((f32_bits(smeared.get3(2.5, 3.25, -1.5)) == 3202393198u &&
           std::holds_alternative<std::array<float, 2>>(range) &&
           f32_bits(std::get<std::array<float, 2>>(range)[0]) == f32_bits(-2.125f) &&
           f32_bits(std::get<std::array<float, 2>>(range)[1]) == f32_bits(2.125f) &&
           std::holds_alternative<NanRange>(invalid.range())),
          "smeared sample and range");
  }

  {
    const auto volume_result = DensityVolume::create({1, 1, 1}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume& volume = std::get<DensityVolume>(volume_result);

    LegacyRandom values_rng(0);
    std::array<float, 5> values{};
    for (float& value : values) {
      value = f32_from_bits(static_cast<std::uint32_t>(values_rng.next_int()));
    }
    const std::array<std::uint32_t, 5> initial{3139482720u, 3571011896u, 1033096058u,
                                               2604232894u, 2737687030u};
    bool initial_ok = true;
    for (std::size_t i = 0; i < values.size(); ++i) initial_ok &= f32_bits(values[i]) == initial[i];

    const auto error = noise.add_to_volume(std::span<float>(values.data(), values.size()), volume,
                                           1.0, 1.0, 1.0f);
    bool tail_ok = true;
    for (std::size_t i = 1; i < values.size(); ++i) tail_ok &= f32_bits(values[i]) == initial[i];
    const auto too_large_result = DensityVolume::create({2, 2, 2}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume& too_large = std::get<DensityVolume>(too_large_result);
    const auto short_error = noise.add_to_volume(std::span<float>(values.data(), values.size()),
                                                  too_large, 1.0, 1.0, 1.0f);
    CHECK(std::holds_alternative<DensityVolume>(volume_result) && initial_ok &&
              !error.has_value() && f32_bits(values[0]) == 3184062705u && tail_ok &&
              short_error.has_value() && *short_error == DensityError::BufferTooShort &&
              f32_bits(values[0]) == 3184062705u,
          "small volume accumulation, tail and short buffer");
  }

  {
    const auto volume_result = DensityVolume::create({2, 5, 2}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume& volume = std::get<DensityVolume>(volume_result);
    static constexpr std::array<std::uint32_t, 22> expected{
        3183733582u, 1009096164u, 1034287400u, 3200672765u, 1034358910u,
        1047072722u, 1047385530u, 3189111188u, 1053011928u, 1046130347u,
        3183638953u, 1050107740u, 1035369160u, 1026985443u, 1033070054u,
        3197672310u, 3194395096u, 1054502191u, 3182110755u, 3206025226u,
        0u, 0u,
    };
    std::array<float, expected.size()> buffer{};
    const auto error = noise.add_to_volume(std::span<float>(buffer.data(), buffer.size()), volume,
                                           1.0, 1.0, 1.0f);
    bool matches = !error.has_value();
    for (std::size_t i = 0; i < buffer.size(); ++i) matches &= f32_bits(buffer[i]) == expected[i];
    CHECK(matches, "batched volume samples");
  }

  {
    const auto volume_result = DensityVolume::create({2, 5, 2}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume& volume = std::get<DensityVolume>(volume_result);
    static constexpr std::array<std::uint64_t, 4> needed{0b00010, 0b01000, 0b01010, 0b00000};
    static constexpr std::array<std::uint32_t, 22> expected{
        0u, 1009096164u, 1034287400u, 3200672765u, 1034358910u,
        0u, 0u, 0u, 1053011928u, 0u,
        0u, 1050107740u, 1035369160u, 1026985443u, 1033070054u,
        0u, 0u, 0u, 0u, 0u,
        0u, 0u,
    };
    std::array<float, expected.size()> buffer{};
    const auto error = noise.add_to_needed(std::span<float>(buffer.data(), buffer.size()), volume,
                                           1.0, 1.0, 1.0f,
                                           std::span<const std::uint64_t>(needed.data(), needed.size()));
    bool matches = !error.has_value();
    for (std::size_t i = 0; i < buffer.size(); ++i) matches &= f32_bits(buffer[i]) == expected[i];
    CHECK(matches, "needed mask volume samples");
  }

  {
    const auto volume_result = DensityVolume::create({2, 5, 2}, {0, 0, 0}, {1, 1, 1});
    const DensityVolume& volume = std::get<DensityVolume>(volume_result);
    LegacyRandom seeded(0);
    const SmearedPerlinNoise smeared = SmearedPerlinNoise::create(seeded, 0.125);
    static constexpr std::array<std::uint32_t, 22> expected{
        3183733582u, 3188946400u, 1053859778u, 3204279697u, 3199737344u,
        1047072722u, 1060277125u, 1020413221u, 1060283312u, 1059818208u,
        3183638953u, 1053730478u, 1057653048u, 1057455219u, 1057985955u,
        3197672310u, 3204726412u, 1058478302u, 1053704994u, 3208369631u,
        0u, 0u,
    };
    std::array<float, expected.size()> buffer{};
    const auto error = smeared.add_to_volume(std::span<float>(buffer.data(), buffer.size()), volume,
                                             1.0, 1.0, 1.0f);
    bool matches = !error.has_value();
    for (std::size_t i = 0; i < buffer.size(); ++i) matches &= f32_bits(buffer[i]) == expected[i];
    CHECK(matches, "smeared volume samples");
  }

  std::cout << "ok\n";
  return 0;
}
