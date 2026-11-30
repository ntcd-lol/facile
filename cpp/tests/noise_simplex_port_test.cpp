#include "facile/core/noise_simplex.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {

std::uint32_t f32_bits(float value) { return std::bit_cast<std::uint32_t>(value); }
std::uint64_t f64_bits(double value) { return std::bit_cast<std::uint64_t>(value); }

bool expect(bool condition, const char* label) {
  if (!condition) {
    std::cerr << label << '\n';
    return false;
  }
  return true;
}

} // namespace

int main() {
  using namespace facile::core;

  // Seed zero with skipped offsets: the Rust unit test pins these values.
  LegacyRandom rng(0);
  const SimplexNoise noise = SimplexNoise::with_skipped_offsets(rng, true);

  if (!expect(noise.table().offsets() == std::array<double, 3>{0.0, 0.0, 0.0}, "offsets")) return 1;
  // Three double draws plus 256 bounded draws, then this is the next long.
  if (!expect(rng.next_long() == -6819959017335327829LL, "draw order")) return 1;
  const auto& permutation = noise.table().permutations();
  if (!expect(permutation[0] == 140 && permutation[1] == 157 && permutation[2] == 53 &&
                  permutation[3] == 179,
              "permutations"))
    return 1;
  if (!expect(noise.range() == std::array<float, 2>{-2.0f, 2.0f}, "range")) return 1;
  if (!expect(f32_bits(noise.get2(0.25, 0.75)) == 3146180247u, "get2")) return 1;
  if (!expect(f32_bits(noise.get3(0.25, 0.5, 0.75)) == 1062011824u, "get3")) return 1;
  if (!expect(f64_bits(noise.get2_f64(0.25, 0.75)) == 0xbf70dcd2ed15e052ULL, "get2_f64")) return 1;
  if (!expect(f64_bits(noise.get3_f64(0.25, 0.5, 0.75)) == 0x3fe9a075f6fd21fbULL, "get3_f64"))
    return 1;

  // Default construction consumes the same RNG stream with scale 256.
  LegacyRandom seeded(1234);
  const SimplexNoise offset_noise = SimplexNoise::from_random(seeded);
  if (!expect(f64_bits(offset_noise.table().offsets()[0]) == 0x4064b0cd12140cbeULL &&
                  f64_bits(offset_noise.get2_f64(0.25, 0.75)) == 0xbfdda97affd2c1c9ULL,
              "offset path"))
    return 1;

  // NaN reaches the corner arithmetic; a far enough corner contributes zero.
  if (!expect(std::isnan(noise.get3_f64(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0)) &&
                  noise.get3_f64(1.0, 2.0, 3.0) == 0.0,
              "corner edges"))
    return 1;

  std::cout << "ok\n";
  return 0;
}
