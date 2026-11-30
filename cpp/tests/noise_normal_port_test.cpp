#include "facile/core/noise_normal.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

int main() {
  using namespace facile::core;

  auto expect = [](bool condition, const char* label) {
    if (!condition) {
      std::cerr << label << '\n';
      return false;
    }
    return true;
  };
  const auto bits32 = [](float value) { return std::bit_cast<std::uint32_t>(value); };
  const auto bits64 = [](double value) { return std::bit_cast<std::uint64_t>(value); };

  // Builder validation order and Rust's Result errors.
  {
    NormalNoiseBuilder builder;
    if (!expect(builder.set_amplitude_modifier(-1, 0.0) == NoiseBuildError::ModifierIndex, "modifier index") ||
        !expect(!builder.set_octave_count(3).has_value(), "octave count") ||
        !expect(!builder.set_amplitude_modifier(1, 0.0).has_value(), "amplitude modifier") ||
        !expect(builder.set_octave_count(4) == NoiseBuildError::CountAfterModifiers, "count after modifiers")) {
      return 1;
    }
    NormalNoiseBuilder negative;
    (void)negative.set_octave_count(-1);
    NormalNoiseBuilder many;
    (void)many.set_octave_count(4097);
    const std::vector<double> no_amplitudes;
    if (!expect(negative.build().error == NoiseBuildError::NegativeOctaveCount, "negative octaves") ||
        !expect(many.build().error == NoiseBuildError::TooManyOctaves, "too many octaves") ||
        !expect(NormalNoise::create_parity(0, no_amplitudes).error == NoiseBuildError::EmptyAmplitudes,
                "empty amplitudes")) {
      return 1;
    }
  }

  // Default builder: normalization factor, single octave at frequency 1, range [-2, 2].
  {
    const auto definition = NormalNoise::builder().build();
    if (!expect(definition.ok(), "default build") ||
        !expect(bits64(definition.value->normalization_factor()) == 4606031705540481967ULL, "default factor") ||
        !expect(definition.value->octaves().size() == 1, "default octave count")) {
      return 1;
    }
    const auto& octave = definition.value->octaves()[0];
    if (!expect(octave.octave_index == 0 && octave.seed() == "octave_0", "default octave index") ||
        !expect(bits64(octave.frequency) == 4607182418800017408ULL, "default frequency") ||
        !expect(bits64(octave.amplitude) == 4607182418800017408ULL, "default amplitude") ||
        !expect(bits32(definition.value->range()[1]) == 1073741824U, "default range")) {
      return 1;
    }
  }

  // The Rust normal-noise reference case (base octave -3, middle amplitude zero).
  std::optional<NormalNoise> definition;
  {
    auto builder = NormalNoise::builder();
    (void)builder.set_base_octave(-3);
    (void)builder.set_octave_count(3);
    (void)builder.set_amplitude_modifier(1, 0.0);
    const auto made = builder.build();
    if (!expect(made.ok(), "modified build") ||
        !expect(bits64(made.value->normalization_factor()) == 4607442513526237848ULL, "modified factor") ||
        !expect(made.value->octaves().size() == 2, "zero amplitude skipped")) {
      return 1;
    }
    const auto& octaves = made.value->octaves();
    if (!expect(octaves[0].octave_index == -3 && octaves[1].octave_index == -1, "octave indices") ||
        !expect(octaves[0].seed() == "octave_-3", "seed") ||
        !expect(bits64(octaves[0].frequency) == 4593671619917905920ULL, "first frequency") ||
        !expect(bits64(octaves[0].amplitude) == 4603322190547985554ULL, "first amplitude") ||
        !expect(bits64(octaves[1].amplitude) == 4594314991293244562ULL, "second amplitude") ||
        !expect(bits32(made.value->range()[1]) == 1068948334U, "modified range")) {
      return 1;
    }
    definition = made.value;
  }

  // Modern create(): two forks, two Perlin layers per octave, exact sample and parent draw.
  {
    LegacyRandom random(0);
    const auto created = definition->create(random);
    if (!expect(created.ok(), "modern create") || !expect(created.value->layers().size() == 4, "modern layers")) {
      return 1;
    }
    const auto& layers = created.value->layers();
    if (!expect(bits64(layers[0].frequency) == 4593671619917905920ULL &&
                    bits64(layers[1].frequency) == 4593753256164927742ULL &&
                    bits64(layers[2].frequency) == 4602678819172646912ULL &&
                    bits64(layers[3].frequency) == 4602760455419668734ULL,
                "modern frequencies") ||
        !expect(bits32(layers[0].amplitude) == 1058716654U && bits32(layers[2].amplitude) == 1041939438U,
                "modern amplitudes") ||
        !expect(bits32(created.value->get3(0.0, 0.0, 0.0)) == 1042650710U, "modern sample") ||
        !expect(random.next_long() == -6688467811848818630LL, "modern parent draw")) {
      return 1;
    }
  }

  // The legacy Nether biome path consumes the parent stream in reverse order.
  {
    LegacyRandom random(0);
    const auto created = definition->create_for_legacy_nether_biome(random);
    if (!expect(created.ok(), "legacy biome create") ||
        !expect(created.value->layers().size() == 4, "legacy biome layers") ||
        !expect(bits32(created.value->get3(0.0, 0.0, 0.0)) == 3199632936U, "legacy biome sample") ||
        !expect(random.next_long() == 4966550093728345520LL, "legacy biome parent draw")) {
      return 1;
    }
  }

  // Work-bound failures draw nothing from the parent stream.
  {
    LegacyRandom random(0);
    const std::vector<double> amplitudes{1.0};
    const auto rejected = create_legacy_fbm(random, std::numeric_limits<std::int32_t>::min(), amplitudes);
    if (!expect(rejected.error == NoiseBuildError::LegacyWorkLimit, "legacy work limit") ||
        !expect(random.next_long() == -4962768465676381896LL, "unchanged parent draw")) {
      return 1;
    }
  }

  // Positive octaves fail after one Perlin construction; a zero-octave base succeeds.
  {
    LegacyRandom random(0);
    const std::vector<double> empty_amplitudes;
    const auto rejected = create_legacy_fbm(random, 2, empty_amplitudes);
    if (!expect(rejected.error == NoiseBuildError::PositiveLegacyOctaves, "legacy positive octaves") ||
        !expect(random.next_long() == -6819959017335327829LL, "legacy failure draw")) {
      return 1;
    }
    LegacyRandom other(0);
    const std::vector<double> amplitudes{1.0};
    const auto created = create_legacy_fbm(other, 0, amplitudes);
    if (!expect(created.ok(), "legacy fbm") || !expect(created.value->layers().size() == 1, "legacy fbm layer") ||
        !expect(bits64(created.value->layers()[0].frequency) == 4607182418800017408ULL, "legacy fbm frequency") ||
        !expect(bits32(created.value->layers()[0].amplitude) == 1065353216U, "legacy fbm amplitude") ||
        !expect(other.next_long() == -6819959017335327829LL, "legacy success draw")) {
      return 1;
    }
  }

  // create_parity derives its base amplitude from the legacy parity factor.
  {
    const std::vector<double> amplitudes{0.5, 0.0, 1.0};
    const auto parity = NormalNoise::create_parity(-2, amplitudes);
    if (!expect(parity.ok(), "parity build") ||
        !expect(bits64(parity.value->normalization_factor()) == 4607949110197513321ULL, "parity factor") ||
        !expect(parity.value->octaves().size() == 2, "parity octave count") ||
        !expect(parity.value->octaves()[0].octave_index == -2 && parity.value->octaves()[1].octave_index == 0,
                "parity indices") ||
        !expect(bits64(parity.value->octaves()[0].amplitude) == 4599169394277167983ULL &&
                    bits64(parity.value->octaves()[1].amplitude) == 4594665794649797487ULL,
                "parity amplitudes") ||
        !expect(bits32(parity.value->range()[1]) == 1063936604U, "parity range")) {
      return 1;
    }
  }

  // power_of_two covers exact subnormals and saturation; octave indices wrap.
  {
    auto builder = NormalNoise::builder();
    (void)builder.set_normalization(Normalization::Disabled);
    (void)builder.set_base_octave(-1075);
    const auto zero = builder.build();
    (void)builder.set_base_octave(-1074);
    const auto subnormal = builder.build();
    (void)builder.set_base_octave(1024);
    const auto infinite = builder.build();
    if (!expect(zero.ok() && subnormal.ok() && infinite.ok(), "power-of-two builds")) {
      return 1;
    }
    if (!expect(zero.value->octaves()[0].frequency == 0.0, "power -1075") ||
        !expect(bits64(subnormal.value->octaves()[0].frequency) == 1ULL, "power -1074") ||
        !expect(std::isinf(infinite.value->octaves()[0].frequency), "power 1024")) {
      return 1;
    }
    (void)builder.set_base_octave(std::numeric_limits<std::int32_t>::max());
    (void)builder.set_octave_count(2);
    const auto wrapped = builder.build();
    if (!expect(wrapped.value->octaves()[0].octave_index == std::numeric_limits<std::int32_t>::max() &&
                    wrapped.value->octaves()[1].octave_index == std::numeric_limits<std::int32_t>::min(),
                "wrapped octave index")) {
      return 1;
    }
  }

  // NaN interval bounds are an error, and Display strings match Rust verbatim.
  {
    auto builder = NormalNoise::builder();
    (void)builder.set_base_amplitude(std::numeric_limits<double>::quiet_NaN());
    (void)builder.set_normalization(Normalization::Disabled);
    if (!expect(builder.build().error == NoiseBuildError::NanRange, "NaN range") ||
        !expect(noise_build_error_message(NoiseBuildError::ModifierIndex) ==
                    "amplitude modifier index is outside the octave range",
                "error message") ||
        !expect(noise_build_error_message(NoiseBuildError::NanRange) == "noise interval bounds cannot include NaN",
                "NaN message")) {
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
