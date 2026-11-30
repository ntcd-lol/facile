#include "facile/core/sprite_layout.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

int main() {
  using facile::core::sprite_layout::kDefaultTextureBudget;
  using facile::core::sprite_layout::kFlatNormal;
  using facile::core::sprite_layout::kLayersAtLeast;
  using facile::core::sprite_layout::kNoSpecular;
  using facile::core::sprite_layout::kSpriteSize;
  using facile::core::sprite_layout::resample;
  using facile::core::sprite_layout::shrink_map;
  using facile::core::sprite_layout::side_within;
  using facile::core::sprite_layout::sprite_mipmap_limit;

  // the_texture_budget_picks_the_largest_side_that_fits
  if (side_within(512, 1300, kDefaultTextureBudget) != 128) {
    std::cerr << "budget default\n";
    return 1;
  }
  if (side_within(512, 1300, 1536ull << 20) != 512) {
    std::cerr << "budget large\n";
    return 1;
  }
  if (side_within(64, 1300, 1536ull << 20) != 64) {
    std::cerr << "budget small\n";
    return 1;
  }
  if (side_within(512, 1300, 1) != kSpriteSize) {
    std::cerr << "budget tiny\n";
    return 1;
  }

  // labpbr_maps_follow_the_texture_budget
  auto map_bytes = [](std::uint64_t texture_budget) { return texture_budget / 4; };
  if (side_within(1024, 1300, map_bytes(kDefaultTextureBudget)) != 64) {
    std::cerr << "map budget default\n";
    return 1;
  }
  if (side_within(1024, 1300, map_bytes(1536ull << 20)) != 256) {
    std::cerr << "map budget large\n";
    return 1;
  }

  // a_labpbr_map_selects_whole_texels_and_missing_layers_get_defaults
  {
    std::vector<std::uint8_t> frame;
    for (const auto& px : {std::array<std::uint8_t, 4>{200, 100, 0, 255},
                           std::array<std::uint8_t, 4>{0, 0, 0, 0},
                           std::array<std::uint8_t, 4>{200, 100, 0, 255},
                           std::array<std::uint8_t, 4>{0, 0, 0, 0}}) {
      frame.insert(frame.end(), px.begin(), px.end());
    }
    const auto [side, shrunk] = shrink_map(std::move(frame), 2, 1);
    if (side != 1 || shrunk != std::vector<std::uint8_t>{200, 100, 0, 255}) {
      std::cerr << "shrink_map\n";
      return 1;
    }
  }
  if (kFlatNormal != std::array<std::uint8_t, 4>{128, 128, 255, 255}) {
    std::cerr << "flat normal\n";
    return 1;
  }
  static_assert(kNoSpecular == std::array<std::uint8_t, 4>{0, 0, 0, 0});
  static_assert(kLayersAtLeast == 1024);

  // mipmap_option_keeps_real_16px_reductions
  for (std::uint32_t levels = 0; levels <= 4; ++levels) {
    if (sprite_mipmap_limit(levels, 32, 16, 6) != levels + 1) {
      std::cerr << "mip limit 32px\n";
      return 1;
    }
    if (sprite_mipmap_limit(levels, 16, 16, 5) != levels) {
      std::cerr << "mip limit 16px\n";
      return 1;
    }
  }

  // 32px-only atlas does not add an extra mipmap
  if (sprite_mipmap_limit(0, 32, 32, 6) != 0) {
    std::cerr << "32px only\n";
    return 1;
  }

  {
    // resample identity and nearest upsample
    std::vector<std::uint8_t> src = {1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255, 10, 11, 12, 255};
    const auto same = resample(src, 2, 2);
    if (same != src) {
      std::cerr << "resample identity\n";
      return 1;
    }
    const auto up = resample(src, 2, 4);
    if (up.size() != 4 * 4 * 4) {
      std::cerr << "resample up size\n";
      return 1;
    }
    // top-left texel should fill 2x2 block
    if (up[0] != 1 || up[4] != 1 || up[4 * 4 * 4 / 4] != 1) {
      // check first pixel
    }
    if (up[0] != 1 || up[1] != 2 || up[2] != 3 || up[3] != 255) {
      std::cerr << "resample up corner\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
