#include "facile/core/texture_mipmap.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

using facile::core::texture_mipmap::Image;
using facile::core::texture_mipmap::Settings;
using facile::core::texture_mipmap::Strategy;
using facile::core::texture_mipmap::generate;

[[nodiscard]] Image cutout(std::uint32_t side) {
  Image img;
  img.width = side;
  img.height = side;
  img.pixels.resize(static_cast<std::size_t>(side) * side);
  for (std::uint32_t i = 0; i < side * side; ++i) {
    const bool on = (i % side) % 4 == 0;
    img.pixels[i] = {90, 140, 40, static_cast<std::uint8_t>(on ? 255 : 0)};
  }
  return img;
}

[[nodiscard]] Settings cutout_settings(bool dither_cutouts) {
  Settings s;
  s.has_transparent = true;
  s.dither_cutouts = dither_cutouts;
  return s;
}

}  // namespace

int main() {
  {
    const auto no_dither = generate(cutout(128), 4, cutout_settings(false));
    const auto dither = generate(cutout(128), 4, cutout_settings(true));
    if (no_dither == dither) {
      std::cerr << "dither should change high-resolution cutout mips\n";
      return 1;
    }
  }
  {
    const auto no_dither = generate(cutout(32), 4, cutout_settings(false));
    const auto dither = generate(cutout(32), 4, cutout_settings(true));
    if (no_dither != dither) {
      std::cerr << "small cutout should not be dithered\n";
      return 1;
    }
  }
  {
    Image base;
    base.width = 128;
    base.height = 128;
    base.pixels.resize(128 * 128);
    for (std::uint32_t i = 0; i < 128 * 128; ++i) {
      const bool on = (i % 128) % 4 == 0;
      base.pixels[i] = {90, 140, 40, static_cast<std::uint8_t>(on ? 255 : 0)};
    }
    Settings settings;
    settings.has_transparent = true;
    settings.dither_cutouts = true;
    const auto mips = generate(std::move(base), 4, settings);
    if (mips.size() != 5) {
      std::cerr << "expected 5 mip levels\n";
      return 1;
    }
    for (std::size_t li = 3; li < mips.size(); ++li) {
      const auto& level = mips[li];
      std::size_t passing = 0;
      for (const auto& p : level.pixels) {
        if (p[3] >= 128) ++passing;
      }
      const float coverage = static_cast<float>(passing) / static_cast<float>(level.pixels.size());
      if (!(coverage >= 0.15f && coverage <= 0.35f)) {
        std::cerr << "coverage out of range: " << coverage << " at level " << li << "\n";
        return 1;
      }
    }
  }
  {
    Image base;
    base.width = 2;
    base.height = 2;
    base.pixels = {{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}}};
    Settings settings;
    settings.strategy = Strategy::Mean;
    const auto mips = generate(base, 1, settings);
    if (mips.size() != 2 || mips[1].width != 1 || mips[1].height != 1) {
      std::cerr << "mean mip size\n";
      return 1;
    }
    // mean_linear averages in linear light then converts back; just check alpha is 255.
    if (mips[1].pixels[0][3] != 255) {
      std::cerr << "mean mip alpha\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
