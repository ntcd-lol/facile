#include "facile/world/heightmap.hpp"

#include <iostream>

struct TestChunk {
  std::int32_t min_y_val = -64;
  std::int32_t height_val = 384;
  std::int32_t min_y() const { return min_y_val; }
  std::int32_t height() const { return height_val; }
  std::int32_t highest_section_y() const { return 19; }
  facile::world::HeightmapState block_state(std::int32_t, std::int32_t, std::int32_t) const { return {}; }
};

int main() {
  using namespace facile::world;
  if (kHeightmapTypeAll.size() != 6) return 1;
  if (heightmap_name(HeightmapType::MotionBlockingNoLeaves) != "MOTION_BLOCKING_NO_LEAVES") return 1;
  if (!heightmap_send_to_client(HeightmapType::WorldSurface)) return 1;
  if (heightmap_send_to_client(HeightmapType::WorldSurfaceWg)) return 1;
  if (!heightmap_keep_after_worldgen(HeightmapType::WorldSurface)) return 1;
  if (heightmap_keep_after_worldgen(HeightmapType::OceanFloorWg)) return 1;
  // is_opaque predicates
  HeightmapState air; // is_air=true
  if (heightmap_is_opaque(HeightmapType::WorldSurface, air)) return 1;
  HeightmapState solid; solid.is_air=false; solid.is_air_block=false; solid.blocks_motion_in_heightmap=true; solid.blocks_motion_in_heightmap_no_leaves=true;
  if (!heightmap_is_opaque(HeightmapType::WorldSurface, solid)) return 1;
  if (!heightmap_is_opaque(HeightmapType::OceanFloor, solid)) return 1;
  if (!heightmap_is_opaque(HeightmapType::MotionBlocking, solid)) return 1;
  if (!heightmap_is_opaque(HeightmapType::MotionBlockingNoLeaves, solid)) return 1;
  // Heightmap packed storage + update.
  TestChunk chunk;
  Heightmap hm(HeightmapType::WorldSurface, -64, 384);
  if (hm.first_available(0,0) != -64) { std::cerr << "first\n"; return 1; }
  HeightmapState s; s.is_air=false; s.is_air_block=false;
  if (!hm.update(chunk, 0, 64, 0, s)) { std::cerr << "update\n"; return 1; }
  if (hm.first_available(0,0) != 65) { std::cerr << "first after update " << hm.first_available(0,0) << "\n"; return 1; }
  if (hm.highest_taken(0,0) != 64) { std::cerr << "highest_taken\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
