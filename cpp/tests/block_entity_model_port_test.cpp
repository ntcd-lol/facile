#include "facile/core/block_entity_model.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

using facile::core::block_entity_model::ChestOpenness;
using facile::core::block_entity_model::ChestPart;
using facile::core::block_entity_model::GatewayBeam;
using facile::core::block_entity_model::Kind;
using facile::core::block_entity_model::KindTag;
using facile::core::block_entity_model::SkullType;
using facile::core::block_entity_model::Vec3f;

static bool approx(float a, float b, float eps = 1e-6f) { return std::fabs(a - b) < eps; }

static std::function<std::optional<std::string>(const char*)> props(
    std::initializer_list<std::pair<const char*, const char*>> pairs) {
  std::vector<std::pair<std::string, std::string>> v;
  for (auto& p : pairs) v.push_back({p.first, p.second});
  return [v](const char* k) -> std::optional<std::string> {
    for (auto& p : v) if (p.first == k) return p.second;
    return std::nullopt;
  };
}

static std::function<std::optional<std::string>(const char*)> no_props() {
  return [](const char*) -> std::optional<std::string> { return std::nullopt; };
}

int main() {
  using namespace facile::core::block_entity_model;

  // classifies_vanilla_block_names (ported from block_entity_render.rs)
  {
    auto k = classify("minecraft:light_gray_shulker_box", props({{"facing", "up"}}));
    if (k.tag != KindTag::Shulker || k.shulker_texture != "entity/shulker/shulker_light_gray") {
      std::cerr << "shulker\n"; return 1;
    }
  }
  {
    auto k = classify("minecraft:gray_wall_banner", props({{"facing", "west"}}));
    if (k.tag != KindTag::Banner || k.color != 0x474F52u || !k.wall || !approx(k.angle, 90.0f)) {
      std::cerr << "banner\n"; return 1;
    }
  }
  {
    auto k = classify("minecraft:wither_skeleton_wall_skull", props({{"facing", "north"}}));
    if (k.tag != KindTag::Skull || k.skull_kind != SkullType::WitherSkeleton ||
        !k.skull_wall || *k.skull_wall != "north") {
      std::cerr << "skull wall\n"; return 1;
    }
  }
  {
    auto k = classify("minecraft:piglin_head", props({{"rotation", "4"}}));
    if (k.tag != KindTag::Skull || k.skull_kind != SkullType::Piglin || k.skull_wall.has_value() || k.segment != 4) {
      std::cerr << "piglin\n"; return 1;
    }
  }
  {
    auto k = classify("minecraft:chest", props({{"facing", "north"}, {"type", "left"}}));
    // A north-facing left half connects to the east (clockwise).
    if (k.tag != KindTag::Chest || k.chest_part != ChestPart::Left || !k.double_with ||
        (*k.double_with != std::array<int,3>{1, 0, 0}) || k.texture != "entity/chest/normal_left") {
      std::cerr << "chest left\n"; return 1;
    }
  }
  {
    auto k = classify("minecraft:waxed_oxidized_copper_chest",
                      props({{"facing", "south"}, {"type", "single"}}));
    if (k.tag != KindTag::Chest || k.texture != "entity/chest/copper_oxidized") {
      std::cerr << "waxed oxidized\n"; return 1;
    }
  }
  {
    if (classify("minecraft:lectern", props({{"has_book", "false"}})).tag != KindTag::None) {
      std::cerr << "lectern no book\n"; return 1;
    }
  }
  {
    if (classify("minecraft:furnace", no_props()).tag != KindTag::None) {
      std::cerr << "furnace\n"; return 1;
    }
  }

  // mix_light_matches_shader (ported)
  {
    auto lights = diffuse_lights(false);
    const float up = diffuse({0, 1, 0}, lights);
    const float expected = std::min(1.0f, (lights.first.y + lights.second.y) * 0.6f + 0.4f);
    if (!approx(up, expected)) { std::cerr << "diffuse up\n"; return 1; }
    if (!approx(diffuse({0, -1, 0}, lights), 0.4f)) { std::cerr << "diffuse down\n"; return 1; }
  }

  // direction helpers
  if (y_rot("west") != 90.0f || y_rot("north") != 180.0f || y_rot("east") != 270.0f || y_rot("south") != 0.0f) {
    std::cerr << "y_rot\n"; return 1;
  }
  if (opposite("north") != "south" || opposite("south") != "north" || opposite("west") != "east" ||
      opposite("east") != "west" || opposite("up") != "down" || opposite("down") != "up") {
    std::cerr << "opposite\n"; return 1;
  }
  if (clockwise("north") != "east" || clockwise("east") != "south" || clockwise("south") != "west" ||
      clockwise("west") != "north") {
    std::cerr << "clockwise\n"; return 1;
  }
  {
    auto s = step("north"); if (s != std::array<int,3>{0,0,-1}) { std::cerr << "step north\n"; return 1; }
    s = step("south"); if (s != std::array<int,3>{0,0,1}) { std::cerr << "step south\n"; return 1; }
    s = step("west"); if (s != std::array<int,3>{-1,0,0}) { std::cerr << "step west\n"; return 1; }
    s = step("east"); if (s != std::array<int,3>{1,0,0}) { std::cerr << "step east\n"; return 1; }
    s = step("up"); if (s != std::array<int,3>{0,1,0}) { std::cerr << "step up\n"; return 1; }
    s = step("down"); if (s != std::array<int,3>{0,-1,0}) { std::cerr << "step down\n"; return 1; }
  }

  // dye_prefix longest-first
  {
    auto p = dye_prefix("light_blue_shulker_box");
    if (!p || p->first != 3 || p->second != "shulker_box") { std::cerr << "dye_prefix\n"; return 1; }
    auto p2 = dye_prefix("blue_banner");
    if (!p2 || p2->first != 11 || p2->second != "banner") { std::cerr << "dye_prefix blue\n"; return 1; }
  }

  // vertex_light / pack_color / pack_normal
  if (vertex_light(0xF5) != (15u * 16u | ((5u * 16u) << 8))) { std::cerr << "vertex_light\n"; return 1; }
  if (pack_color(0x112233, 255, 1.0f) != 0xFF332211u) { std::cerr << "pack_color\n"; return 1; }
  {
    auto n = pack_normal({0.0f, 1.0f, 0.0f});
    if (n[0] != 0 || n[1] != 127 || n[2] != 0 || n[3] != 127) { std::cerr << "pack_normal\n"; return 1; }
  }

  // gateway_beam
  {
    auto b = gateway_beam(0, 0, 0.0f, 256, 0);
    if (b.height != 0 || !approx(b.scale, 0.0f) || b.color != 0xFFC74EBDu) { std::cerr << "beam spawn start\n"; return 1; }
    auto b2 = gateway_beam(100, 0, 0.0f, 256, 5);
    // age 100, percent 0.5, scale sin(PI/2)=1, height floor(1*256)=256, spawning
    if (b2.height != 256 || !approx(b2.scale, 1.0f) || b2.color != 0xFFC74EBDu || !approx(b2.animation_time, 5.0f)) {
      std::cerr << "beam spawn mid\n"; return 1;
    }
    auto b3 = gateway_beam(5000, 0, 0.0f, 256, 45);
    if (b3.height != 0 || b3.color != 0) { std::cerr << "beam inactive\n"; return 1; }
    auto b4 = gateway_beam(5000, 20, 0.0f, 256, 41);
    // cooldown 20, percent 1 - 20/40 = 0.5, scale sin(PI/2)=1, height floor(50)=50, purple
    if (b4.height != 50 || b4.color != 0xFF8932B8u || !approx(b4.animation_time, 1.0f)) {
      std::cerr << "beam cooldown\n"; return 1;
    }
  }

  // chest_openness pairing logic (ported from cache_behavior_tests)
  {
    auto left = classify("minecraft:chest", props({{"facing", "north"}, {"type", "left"}}));
    auto right = classify("minecraft:chest", props({{"facing", "north"}, {"type", "right"}}));
    auto trapped_right = classify("minecraft:trapped_chest", props({{"facing", "north"}, {"type", "right"}}));
    auto south_right = classify("minecraft:chest", props({{"facing", "south"}, {"type", "right"}}));

    auto left_kind = chest_openness(
        {0, 64, 0}, left,
        [&](std::array<int,3> pos) -> Kind { return pos[0] == 1 ? trapped_right : Kind{}; },
        [&](std::array<int,3> pos) -> float { return pos[0] == 0 ? 0.0f : 0.8f; });
    if (!(approx(left_kind.open, 0.0f) && !left_kind.other.has_value())) {
      std::cerr << "chest openness trapped\n"; return 1;
    }

    auto wrong_facing = chest_openness(
        {0, 64, 0}, left,
        [&](std::array<int,3> pos) -> Kind { return pos[0] == 1 ? south_right : Kind{}; },
        [&](std::array<int,3> pos) -> float { return pos[0] == 0 ? 0.0f : 0.8f; });
    if (!(approx(wrong_facing.open, 0.0f) && !wrong_facing.other.has_value())) {
      std::cerr << "chest openness facing\n"; return 1;
    }

    auto paired = chest_openness(
        {0, 64, 0}, left,
        [&](std::array<int,3> pos) -> Kind { return pos[0] == 1 ? right : Kind{}; },
        [&](std::array<int,3> pos) -> float { return pos[0] == 0 ? 0.2f : 0.8f; });
    // left combines as combined_openness(other_open, open)
    if (!(approx(paired.open, 0.8f) && paired.other.has_value() && (*paired.other == std::array<int,3>{1,64,0}))) {
      std::cerr << "chest openness paired\n"; return 1;
    }
  }

  // additional classify coverage
  {
    auto k = classify("minecraft:ender_chest", props({{"facing", "east"}}));
    if (k.tag != KindTag::Chest || k.texture != "entity/chest/ender" || k.chest_part != ChestPart::Single) {
      std::cerr << "ender chest\n"; return 1;
    }
    auto s = classify("minecraft:oak_sign", props({{"rotation", "8"}}));
    if (s.tag != KindTag::Sign || s.hanging || s.sign_wall || !approx(s.sign_angle, 180.0f)) { std::cerr << "sign\n"; return 1; }
    auto hs = classify("minecraft:oak_hanging_sign", props({{"rotation", "0"}}));
    if (hs.tag != KindTag::Sign || !hs.hanging || hs.sign_wall) { std::cerr << "hanging sign\n"; return 1; }
    auto g = classify("minecraft:oak_wall_hanging_sign", props({{"facing", "north"}}));
    if (g.tag != KindTag::Sign || !g.hanging || !g.sign_wall || !approx(g.sign_angle, 180.0f)) { std::cerr << "wall hanging\n"; return 1; }
    auto cg = classify("minecraft:waxed_weathered_copper_golem_statue",
                       props({{"facing", "west"}, {"copper_golem_pose", "sitting"}}));
    if (cg.tag != KindTag::CopperGolem || cg.pose != "sitting" || cg.golem_facing != "west" ||
        cg.golem_texture != "entity/copper_golem/copper_golem_weathered") { std::cerr << "golem\n"; return 1; }
  }

  // model table sizes
  if (kModelKeys.size() != 27 || kModelLayers.size() != 27) { std::cerr << "model table\n"; return 1; }
  if (kChestModels.size() != 7) { std::cerr << "chest models\n"; return 1; }

  std::cout << "ok\n";
  return 0;
}