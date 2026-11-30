#include "facile/core/atlas_sources.hpp"

#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

using facile::core::atlas_sources::DirectorySource;
using facile::core::atlas_sources::FileOrigin;
using facile::core::atlas_sources::FilterPattern;
using facile::core::atlas_sources::FilterSource;
using facile::core::atlas_sources::PalettedOrigin;
using facile::core::atlas_sources::PalettedPermutationsSource;
using facile::core::atlas_sources::Region;
using facile::core::atlas_sources::RegionOrigin;
using facile::core::atlas_sources::SingleSource;
using facile::core::atlas_sources::SpriteOrigin;
using facile::core::atlas_sources::SpriteSource;
using facile::core::atlas_sources::UnstitchSource;
using facile::core::atlas_sources::apply_palette;
using facile::core::atlas_sources::generate;
using facile::core::atlas_sources::list;
using facile::core::atlas_sources::qualified;
using facile::core::atlas_sources::texture_path;

[[nodiscard]] std::vector<std::string> textures() {
  std::vector<std::string> t = {
      "minecraft:block/stone",
      "minecraft:entity/sheet",
      "minecraft:item/apple",
      "minecraft:item/stick",
      "minecraft:trims/items/boots_trim",
  };
  std::sort(t.begin(), t.end());
  return t;
}

struct LoadCtx {
  std::vector<std::uint8_t> pixels;
};

facile::core::atlas_sources::Image load_cb(void* ctx, std::string_view /*texture*/, std::string_view /*directory*/) {
  auto* c = static_cast<LoadCtx*>(ctx);
  facile::core::atlas_sources::Image img;
  if (c->pixels.empty()) return img;
  // 4x4 for unstitch test
  img.width = 4;
  img.height = 4;
  img.rgba = c->pixels;
  return img;
}

}  // namespace

int main() {
  if (qualified("stone") != "minecraft:stone" || qualified("a:b") != "a:b") {
    std::cerr << "qualified\n";
    return 1;
  }

  {
    auto p = FilterPattern::compile("stick");
    if (!p || !p->is_match("minecraft/item/stick")) {
      std::cerr << "pattern\n";
      return 1;
    }
  }

  {
    std::vector<SpriteSource> sources;
    sources.push_back(DirectorySource{"item", "item/"});
    sources.push_back(SingleSource{"minecraft:block/stone", std::string("minecraft:item/stone")});
    FilterSource filter;
    filter.path_pattern = FilterPattern::compile("stick");
    sources.push_back(std::move(filter));
    UnstitchSource unstitch;
    unstitch.resource = "minecraft:entity/sheet";
    unstitch.divisor_x = 2.0;
    unstitch.divisor_y = 2.0;
    unstitch.regions.push_back(Region{"minecraft:a", 1.0, 0.0, 1.0, 1.0});
    sources.push_back(std::move(unstitch));
    PalettedPermutationsSource pal;
    pal.textures = {"minecraft:trims/items/boots_trim"};
    pal.palette_key = "minecraft:trims/color_palettes/trim_palette";
    pal.permutations = {{"quartz", "minecraft:trims/color_palettes/quartz"}};
    pal.separator = "_";
    sources.push_back(std::move(pal));

    const auto listed = list(sources, textures());
    std::vector<std::string> ids;
    for (const auto& [k, _] : listed) ids.push_back(k);
    const std::vector<std::string> expected = {
        "minecraft:a",
        "minecraft:item/apple",
        "minecraft:item/stone",
        "minecraft:trims/items/boots_trim_quartz",
    };
    if (ids != expected) {
      std::cerr << "sources_run_in_order ids\n";
      return 1;
    }
    auto it = listed.find("minecraft:item/stone");
    if (it == listed.end() || !std::holds_alternative<FileOrigin>(it->second) ||
        std::get<FileOrigin>(it->second).texture != "minecraft:block/stone") {
      std::cerr << "sources_run_in_order stone origin\n";
      return 1;
    }
  }

  {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(16 * 4);
    for (std::uint8_t i = 0; i < 16; ++i) {
      pixels.push_back(i);
      pixels.push_back(i);
      pixels.push_back(i);
      pixels.push_back(255);
    }
    LoadCtx ctx{pixels};
    SpriteOrigin origin = RegionOrigin{
        "t",
        Region{"s", 1.0, 1.0, 1.0, 1.0},
        2.0,
        2.0,
    };
    const auto out = generate(origin, &ctx, &load_cb);
    if (!out || out->width != 2 || out->height != 2) {
      std::cerr << "unstitch size\n";
      return 1;
    }
    if (out->rgba[0] != 10 || out->rgba[4] != 11 || out->rgba[8] != 14) {
      std::cerr << "unstitch pixels\n";
      return 1;
    }
  }

  {
    std::vector<std::uint32_t> pixels = {0xFF112233u, 0x80112233u, 0x00112233u, 0xFF445566u};
    const std::vector<std::uint32_t> key = {0xFF112233u};
    const std::vector<std::uint32_t> target = {0xFFAABBCCu};
    if (!apply_palette(pixels, key, target)) {
      std::cerr << "apply_palette failed\n";
      return 1;
    }
    const std::vector<std::uint32_t> expected = {0xFFAABBCCu, 0x80AABBCCu, 0x00112233u, 0xFF445566u};
    if (pixels != expected) {
      std::cerr << "apply_palette result\n";
      return 1;
    }
  }

  {
    const auto p = texture_path("/root", "minecraft:block/stone", "textures");
    if (p.generic_string().find("assets/minecraft/textures/block/stone.png") == std::string::npos) {
      std::cerr << "texture_path\n";
      return 1;
    }
    const auto bad = texture_path("/root", "minecraft:../secret", "textures");
    if (bad.generic_string().find("refused") == std::string::npos) {
      std::cerr << "texture_path refuses traversal\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
