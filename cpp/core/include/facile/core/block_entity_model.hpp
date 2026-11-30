#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "facile/core/trig.hpp"

namespace facile::core::block_entity_model {

struct Vec3f {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;

  [[nodiscard]] constexpr bool operator==(const Vec3f&) const = default;
};

[[nodiscard]] inline Vec3f normalize(Vec3f v) {
  const float n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  if (n == 0.0f) return {0.0f, 0.0f, 0.0f};
  return {v.x / n, v.y / n, v.z / n};
}

[[nodiscard]] inline float dot(Vec3f a, Vec3f b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

enum class ChestPart : std::uint8_t { Single, Left, Right };
enum class SkullType : std::uint8_t {
  Skeleton,
  WitherSkeleton,
  Zombie,
  Creeper,
  Dragon,
  Piglin,
  Player,
};

enum class KindTag : std::uint8_t {
  None,
  Chest,
  Shulker,
  Banner,
  Skull,
  Bell,
  DecoratedPot,
  Conduit,
  EnchantingTable,
  Lectern,
  CopperGolem,
  EndPortal,
  EndGateway,
  Sign,
};

struct Kind {
  KindTag tag = KindTag::None;
  // Chest
  std::string block;
  std::string texture;
  ChestPart chest_part = ChestPart::Single;
  float y_rot = 0.0f;
  std::optional<std::array<int, 3>> double_with;
  // Shulker
  std::string shulker_texture;
  std::string facing;
  // Banner
  std::uint32_t color = 0;
  bool wall = false;
  float angle = 0.0f;
  // Skull
  SkullType skull_kind = SkullType::Skeleton;
  std::optional<std::string> skull_wall;
  std::uint8_t segment = 0;
  // DecoratedPot
  float pot_y_rot = 0.0f;
  // CopperGolem
  std::string golem_texture;
  std::string pose;
  std::string golem_facing;
  // EndGateway
  std::uint32_t gateway_state = 0;
  // Sign
  bool hanging = false;
  bool sign_wall = false;
  float sign_angle = 0.0f;

  [[nodiscard]] bool operator==(const Kind&) const = default;
};

struct Dye {
  std::string_view name;
  std::uint32_t rgb;
};

inline constexpr std::array<Dye, 16> kDyes = {{
    {"white", 0xF9FFFE},      {"orange", 0xF9801D},    {"magenta", 0xC74EBD},
    {"light_blue", 0x3AB3DA}, {"yellow", 0xFED83D},    {"lime", 0x80C71F},
    {"pink", 0xF38BAA},       {"gray", 0x474F52},      {"light_gray", 0x9D9D97},
    {"cyan", 0x169C9C},       {"purple", 0x8932B8},    {"blue", 0x3C44AA},
    {"brown", 0x835432},      {"green", 0x5E7C16},     {"red", 0xB02E26},
    {"black", 0x1D1D21},
}};

inline constexpr std::array<const char*, 27> kModelKeys = {{
    "chest",
    "double_chest_left",
    "double_chest_right",
    "shulker_box",
    "standing_banner",
    "standing_banner_flag",
    "wall_banner",
    "wall_banner_flag",
    "skeleton_skull",
    "wither_skeleton_skull",
    "zombie_head",
    "creeper_head",
    "dragon_skull",
    "piglin_head",
    "player_head",
    "bell",
    "book",
    "conduit_shell",
    "conduit_cage",
    "conduit_wind",
    "conduit_eye",
    "decorated_pot_base",
    "decorated_pot_sides",
    "copper_golem",
    "copper_golem_running",
    "copper_golem_sitting",
    "copper_golem_star",
}};

inline constexpr std::array<const char*, 27> kModelLayers = {{
    "minecraft:chest#main",
    "minecraft:double_chest_left#main",
    "minecraft:double_chest_right#main",
    "minecraft:shulker_box#main",
    "minecraft:standing_banner#main",
    "minecraft:standing_banner#flag",
    "minecraft:wall_banner#main",
    "minecraft:wall_banner#flag",
    "minecraft:skeleton_skull#main",
    "minecraft:wither_skeleton_skull#main",
    "minecraft:zombie_head#main",
    "minecraft:creeper_head#main",
    "minecraft:dragon_skull#main",
    "minecraft:piglin_head#main",
    "minecraft:player_head#main",
    "minecraft:bell#main",
    "minecraft:book#main",
    "minecraft:conduit#shell",
    "minecraft:conduit#cage",
    "minecraft:conduit#wind",
    "minecraft:conduit#eye",
    "minecraft:decorated_pot_base#main",
    "minecraft:decorated_pot_sides#main",
    "minecraft:copper_golem#main",
    "minecraft:copper_golem_running#main",
    "minecraft:copper_golem_sitting#main",
    "minecraft:copper_golem_star#main",
}};

inline constexpr std::array<const char*, 7> kChestModels = {{
    "chest",
    "double_chest_left",
    "double_chest_right",
    "trapped_chest",
    "trapped_chest_left",
    "trapped_chest_right",
    "ender_chest",
}};

[[nodiscard]] inline std::pair<Vec3f, Vec3f> diffuse_lights(bool nether) {
  const Vec3f l0 = normalize({0.2f, 1.0f, -0.7f});
  const Vec3f l1 = normalize(nether ? Vec3f{-0.2f, -1.0f, 0.7f} : Vec3f{-0.2f, 1.0f, 0.7f});
  return {l0, l1};
}

[[nodiscard]] inline float diffuse(Vec3f normal, std::pair<Vec3f, Vec3f> lights) {
  const float v = (std::max(0.0f, dot(lights.first, normal)) +
                   std::max(0.0f, dot(lights.second, normal))) *
                      0.6f +
                  0.4f;
  return std::min(1.0f, v);
}

[[nodiscard]] inline std::uint32_t vertex_light(std::uint8_t packed) {
  return static_cast<std::uint32_t>(packed >> 4) * 16u |
         ((static_cast<std::uint32_t>(packed & 15u) * 16u) << 8);
}

[[nodiscard]] inline std::uint32_t pack_color(std::uint32_t rgb, std::uint32_t alpha,
                                              float brightness) {
  const auto c = [&](std::uint32_t shift) -> std::uint32_t {
    return static_cast<std::uint32_t>(static_cast<float>((rgb >> shift) & 255u) * brightness);
  };
  return (alpha << 24) | (c(0) << 16) | (c(8) << 8) | c(16);
}

[[nodiscard]] inline std::array<std::int8_t, 4> pack_normal(Vec3f normal) {
  const auto c = [](float v) -> std::int8_t {
    const float clamped = std::clamp(v, -1.0f, 1.0f);
    return static_cast<std::int8_t>(std::lround(clamped * 127.0f));
  };
  return {c(normal.x), c(normal.y), c(normal.z), static_cast<std::int8_t>(127)};
}

[[nodiscard]] inline float y_rot(std::string_view facing) {
  if (facing == "west") return 90.0f;
  if (facing == "north") return 180.0f;
  if (facing == "east") return 270.0f;
  return 0.0f;
}

[[nodiscard]] inline std::string_view opposite(std::string_view facing) {
  if (facing == "north") return "south";
  if (facing == "south") return "north";
  if (facing == "west") return "east";
  if (facing == "east") return "west";
  if (facing == "up") return "down";
  return "up";
}

[[nodiscard]] inline std::string_view clockwise(std::string_view facing) {
  if (facing == "north") return "east";
  if (facing == "east") return "south";
  if (facing == "south") return "west";
  return "north";
}

[[nodiscard]] inline std::array<int, 3> step(std::string_view facing) {
  if (facing == "north") return {0, 0, -1};
  if (facing == "south") return {0, 0, 1};
  if (facing == "west") return {-1, 0, 0};
  if (facing == "east") return {1, 0, 0};
  if (facing == "up") return {0, 1, 0};
  return {0, -1, 0};
}

[[nodiscard]] inline std::string_view intern_facing(std::string_view facing) {
  if (facing == "north") return "north";
  if (facing == "south") return "south";
  if (facing == "west") return "west";
  if (facing == "east") return "east";
  if (facing == "up") return "up";
  return "down";
}

[[nodiscard]] inline std::optional<std::pair<std::size_t, std::string_view>> dye_prefix(
    std::string_view name) {
  static constexpr std::array<std::size_t, 16> kOrder = {3, 8, 2, 1, 4, 10, 0, 12, 13, 15, 5, 6, 7, 9, 11, 14};
  for (std::size_t i : kOrder) {
    const std::string_view prefix = kDyes[i].name;
    if (name.size() > prefix.size() + 1 && name.substr(0, prefix.size()) == prefix &&
        name[prefix.size()] == '_') {
      return std::pair<std::size_t, std::string_view>{i, name.substr(prefix.size() + 1)};
    }
  }
  return std::nullopt;
}

[[nodiscard]] inline Kind make_sign(bool hanging, bool wall, float angle) {
  Kind k;
  k.tag = KindTag::Sign;
  k.hanging = hanging;
  k.sign_wall = wall;
  k.sign_angle = angle;
  return k;
}

template <typename Prop>
[[nodiscard]] inline Kind sign_kind(bool hanging, bool wall, Prop&& prop) {
  float angle = 0.0f;
  if (wall) {
    auto facing = prop("facing");
    angle = y_rot(intern_facing(facing.value_or("")));
  } else {
    auto rot = prop("rotation");
    if (rot) {
      try {
        angle = std::stof(*rot) * 22.5f;
      } catch (...) {
        angle = 0.0f;
      }
    }
  }
  return make_sign(hanging, wall, angle);
}

// Mirrors signs::sign_kind: returns Some(hanging) for vanilla/unnamespaced signs, None otherwise.
[[nodiscard]] inline std::optional<bool> sign_kind_of_name(std::string_view name) {
  if (name.rfind("minecraft:", 0) == 0) name.remove_prefix(10);
  if (name.find(':') != std::string_view::npos) return std::nullopt;
  const auto ends = [&](std::string_view suffix) {
    return name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix;
  };
  if (name == "hanging_sign" || ends("_hanging_sign")) return true;
  if (name == "sign" || ends("_sign")) return false;
  return std::nullopt;
}

template <typename Prop>
[[nodiscard]] inline Kind classify(std::string_view name, Prop&& prop) {
  if (name.rfind("minecraft:", 0) == 0) name.remove_prefix(10);
  const auto facing = [&]() { return intern_facing(prop("facing").value_or("")); };
  const auto chest = [&](const char* texture, const char* left, const char* right) {
    Kind k;
    k.tag = KindTag::Chest;
    k.block = std::string(name);
    const std::string_view f = facing();
    k.y_rot = y_rot(f);
    const auto type = prop("type");
    if (type && *type == "left") k.chest_part = ChestPart::Left;
    else if (type && *type == "right") k.chest_part = ChestPart::Right;
    else k.chest_part = ChestPart::Single;
    if (k.chest_part == ChestPart::Single) {
      k.texture = texture;
      k.double_with = std::nullopt;
    } else if (k.chest_part == ChestPart::Left) {
      k.texture = left;
      k.double_with = step(clockwise(f));
    } else {
      k.texture = right;
      k.double_with = step(opposite(clockwise(f)));
    }
    return k;
  };

  if (auto hanging = sign_kind_of_name(name)) {
    const bool wall = name.find("_wall_") != std::string_view::npos;
    return sign_kind(*hanging, wall, prop);
  }

  std::string_view unwaxed = name;
  if (unwaxed.rfind("waxed_", 0) == 0) unwaxed.remove_prefix(6);

  if (unwaxed == "chest")
    return chest("entity/chest/normal", "entity/chest/normal_left", "entity/chest/normal_right");
  if (unwaxed == "trapped_chest")
    return chest("entity/chest/trapped", "entity/chest/trapped_left", "entity/chest/trapped_right");
  if (unwaxed == "ender_chest")
    return chest("entity/chest/ender", "entity/chest/ender", "entity/chest/ender");
  if (unwaxed == "copper_chest")
    return chest("entity/chest/copper", "entity/chest/copper_left", "entity/chest/copper_right");
  if (unwaxed == "exposed_copper_chest")
    return chest("entity/chest/copper_exposed", "entity/chest/copper_exposed_left",
                 "entity/chest/copper_exposed_right");
  if (unwaxed == "weathered_copper_chest")
    return chest("entity/chest/copper_weathered", "entity/chest/copper_weathered_left",
                 "entity/chest/copper_weathered_right");
  if (unwaxed == "oxidized_copper_chest")
    return chest("entity/chest/copper_oxidized", "entity/chest/copper_oxidized_left",
                 "entity/chest/copper_oxidized_right");
  if (unwaxed == "shulker_box") {
    Kind k;
    k.tag = KindTag::Shulker;
    k.shulker_texture = "entity/shulker/shulker";
    k.facing = std::string(facing());
    return k;
  }
  if (unwaxed == "bell") { Kind k; k.tag = KindTag::Bell; return k; }
  if (unwaxed == "decorated_pot") {
    Kind k; k.tag = KindTag::DecoratedPot; k.pot_y_rot = y_rot(facing()); return k;
  }
  if (unwaxed == "conduit") { Kind k; k.tag = KindTag::Conduit; return k; }
  if (unwaxed == "end_portal") { Kind k; k.tag = KindTag::EndPortal; return k; }
  if (unwaxed == "end_gateway") { Kind k; k.tag = KindTag::EndGateway; k.gateway_state = 0; return k; }
  if (unwaxed == "enchanting_table") { Kind k; k.tag = KindTag::EnchantingTable; return k; }
  if (unwaxed == "lectern") {
    const auto has_book = prop("has_book");
    if (has_book && *has_book == "true") {
      Kind k; k.tag = KindTag::Lectern; k.y_rot = y_rot(clockwise(facing())); return k;
    }
    return Kind{};
  }

  const auto copper = [&](std::string_view prefix, const char* texture) -> std::optional<Kind> {
    if (unwaxed != prefix) return std::nullopt;
    Kind k;
    k.tag = KindTag::CopperGolem;
    k.golem_texture = texture;
    const auto p = prop("copper_golem_pose");
    if (p && *p == "running") k.pose = "running";
    else if (p && *p == "sitting") k.pose = "sitting";
    else if (p && *p == "star") k.pose = "star";
    else k.pose = "standing";
    k.golem_facing = std::string(facing());
    return k;
  };
  if (auto k = copper("copper_golem_statue", "entity/copper_golem/copper_golem")) return *k;
  if (auto k = copper("exposed_copper_golem_statue", "entity/copper_golem/copper_golem_exposed")) return *k;
  if (auto k = copper("weathered_copper_golem_statue", "entity/copper_golem/copper_golem_weathered")) return *k;
  if (auto k = copper("oxidized_copper_golem_statue", "entity/copper_golem/copper_golem_oxidized")) return *k;

  const auto skull = [&](std::string_view base) -> std::optional<SkullType> {
    if (base == "skeleton_skull") return SkullType::Skeleton;
    if (base == "wither_skeleton_skull") return SkullType::WitherSkeleton;
    if (base == "zombie_head") return SkullType::Zombie;
    if (base == "creeper_head") return SkullType::Creeper;
    if (base == "dragon_head") return SkullType::Dragon;
    if (base == "piglin_head") return SkullType::Piglin;
    if (base == "player_head") return SkullType::Player;
    return std::nullopt;
  };

  if (auto sk = skull(name)) {
    Kind k; k.tag = KindTag::Skull; k.skull_kind = *sk;
    const auto rot = prop("rotation");
    if (rot) { try { k.segment = static_cast<std::uint8_t>(std::stoi(*rot)); } catch (...) { k.segment = 0; } }
    return k;
  }
  if (name.find("_wall_") != std::string_view::npos) {
    std::string replaced(name);
    const auto pos = replaced.find("_wall_");
    if (pos != std::string::npos) replaced.replace(pos, 6, "_");
    if (auto sk = skull(replaced)) {
      Kind k; k.tag = KindTag::Skull; k.skull_kind = *sk; k.skull_wall = std::string(facing()); k.segment = 0; return k;
    }
  }

  if (auto dp = dye_prefix(name)) {
    const auto [dye, rest] = *dp;
    if (rest == "shulker_box") {
      Kind k; k.tag = KindTag::Shulker;
      k.shulker_texture = std::string("entity/shulker/shulker_") + std::string(kDyes[dye].name);
      k.facing = std::string(facing());
      return k;
    }
    if (rest == "banner") {
      float segment = 0.0f;
      auto r = prop("rotation");
      if (r) { try { segment = std::stof(*r); } catch (...) { segment = 0.0f; } }
      Kind k; k.tag = KindTag::Banner; k.color = kDyes[dye].rgb; k.wall = false; k.angle = segment * 22.5f; return k;
    }
    if (rest == "wall_banner") {
      Kind k; k.tag = KindTag::Banner; k.color = kDyes[dye].rgb; k.wall = true; k.angle = y_rot(facing()); return k;
    }
  }

  return Kind{};
}

struct GatewayBeam {
  int height = 0;
  float scale = 0.0f;
  std::uint32_t color = 0;
  float animation_time = 0.0f;

  [[nodiscard]] bool operator==(const GatewayBeam&) const = default;
};

[[nodiscard]] inline float java_max_f32(float a, float b) {
  if (std::isnan(a)) return a;
  if (a == 0.0f && b == 0.0f && std::bit_cast<std::uint32_t>(a) != std::bit_cast<std::uint32_t>(b)) return 0.0f;
  return (a >= b) ? a : b;
}

[[nodiscard]] inline float combined_openness(float first, std::optional<float> second) {
  return second ? java_max_f32(first, *second) : first;
}

[[nodiscard]] inline float chest_lid_x_rot(float open) {
  open = 1.0f - open;
  open = 1.0f - open * open * open;
  return -(open * 1.5707963267948966f);
}

struct ChestOpenness {
  float open = 0.0f;
  std::optional<std::array<int, 3>> other;

  [[nodiscard]] bool operator==(const ChestOpenness&) const = default;
};

// `ChestRenderer.extractRenderState`'s openness for a double chest:
// `DoubleBlockCombiner.combineWithNeigbour` pairs only same block, opposite half, same y_rot.
template <typename NeighborKindFn, typename LidFn>
[[nodiscard]] inline ChestOpenness chest_openness(std::array<int, 3> pos, const Kind& kind,
                                                  NeighborKindFn&& neighbor_kind, LidFn&& lid) {
  if (kind.tag != KindTag::Chest) return {0.0f, std::nullopt};
  const float open = static_cast<float>(lid(pos));
  if (!kind.double_with) return {open, std::nullopt};
  const auto d = *kind.double_with;
  const std::array<int, 3> other_pos = {pos[0] + d[0], pos[1] + d[1], pos[2] + d[2]};
  const Kind nk = neighbor_kind(other_pos);
  if (nk.tag == KindTag::Chest && nk.block == kind.block && nk.chest_part != ChestPart::Single &&
      nk.chest_part != kind.chest_part && nk.y_rot == kind.y_rot) {
    const float other_open = static_cast<float>(lid(other_pos));
    const float combined = (kind.chest_part == ChestPart::Right)
                               ? combined_openness(open, other_open)
                               : combined_openness(other_open, open);
    return {combined, other_pos};
  }
  return {open, std::nullopt};
}

[[nodiscard]] inline GatewayBeam gateway_beam(std::int64_t age, int cooldown, float partial,
                                              int max_y, std::int64_t game_time) {
  const bool spawning = age < 200;
  if (!spawning && cooldown <= 0) return GatewayBeam{};
  float percent;
  if (spawning) {
    percent = std::clamp((static_cast<float>(age) + partial) / 200.0f, 0.0f, 1.0f);
  } else {
    percent = 1.0f - std::clamp((static_cast<float>(cooldown) - partial) / 40.0f, 0.0f, 1.0f);
  }
  const double distance = spawning ? static_cast<double>(max_y) : 50.0;
  const float scale = facile::core::trig::sin(static_cast<double>(percent * 3.14159265358979323846f));
  GatewayBeam b;
  b.height = static_cast<int>(std::floor(static_cast<double>(scale) * distance));
  b.scale = scale;
  b.color = spawning ? 0xFFC74EBDu : 0xFF8932B8u;
  const std::int64_t rem = game_time % 40;
  b.animation_time = static_cast<float>(rem < 0 ? rem + 40 : rem) + partial;
  return b;
}

} // namespace facile::core::block_entity_model