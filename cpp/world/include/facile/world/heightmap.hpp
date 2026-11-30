#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace facile::world {

// Six Java 26.3 heightmap kinds, ported from horizon-world heightmap.rs.
enum class HeightmapType : std::uint8_t {
  WorldSurfaceWg = 0,
  WorldSurface = 1,
  OceanFloorWg = 2,
  OceanFloor = 3,
  MotionBlocking = 4,
  MotionBlockingNoLeaves = 5,
};

inline constexpr std::array<HeightmapType, 6> kHeightmapTypeAll = {
    HeightmapType::WorldSurfaceWg, HeightmapType::WorldSurface,   HeightmapType::OceanFloorWg,
    HeightmapType::OceanFloor,     HeightmapType::MotionBlocking, HeightmapType::MotionBlockingNoLeaves,
};

[[nodiscard]] constexpr std::string_view heightmap_name(HeightmapType t) {
  switch (t) {
  case HeightmapType::WorldSurfaceWg: return "WORLD_SURFACE_WG";
  case HeightmapType::WorldSurface: return "WORLD_SURFACE";
  case HeightmapType::OceanFloorWg: return "OCEAN_FLOOR_WG";
  case HeightmapType::OceanFloor: return "OCEAN_FLOOR";
  case HeightmapType::MotionBlocking: return "MOTION_BLOCKING";
  case HeightmapType::MotionBlockingNoLeaves: return "MOTION_BLOCKING_NO_LEAVES";
  }
  return "WORLD_SURFACE";
}

[[nodiscard]] constexpr bool heightmap_send_to_client(HeightmapType t) {
  return t == HeightmapType::WorldSurface || t == HeightmapType::MotionBlocking || t == HeightmapType::MotionBlockingNoLeaves;
}

[[nodiscard]] constexpr bool heightmap_keep_after_worldgen(HeightmapType t) {
  return t != HeightmapType::WorldSurfaceWg && t != HeightmapType::OceanFloorWg;
}

// Block-state facts needed for heightmap predicates (Rust HeightmapState).
struct HeightmapState {
  bool is_air = true;
  bool is_air_block = true;
  bool has_fluid = false;
  bool blocks_motion_in_heightmap = false;
  bool blocks_motion_in_heightmap_no_leaves = false;
};

[[nodiscard]] constexpr bool heightmap_is_opaque(HeightmapType t, const HeightmapState& state) {
  switch (t) {
  case HeightmapType::WorldSurfaceWg:
  case HeightmapType::WorldSurface: return !state.is_air;
  case HeightmapType::OceanFloorWg:
  case HeightmapType::OceanFloor: return state.blocks_motion_in_heightmap;
  case HeightmapType::MotionBlocking: return state.blocks_motion_in_heightmap || state.has_fluid;
  case HeightmapType::MotionBlockingNoLeaves: return state.blocks_motion_in_heightmap_no_leaves || state.has_fluid;
  }
  return false;
}

inline constexpr std::array<HeightmapType, 4> kChunkStatusFinalHeightmaps = {
    HeightmapType::WorldSurface, HeightmapType::OceanFloor, HeightmapType::MotionBlocking, HeightmapType::MotionBlockingNoLeaves};

} // namespace facile::world
