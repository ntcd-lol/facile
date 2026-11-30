#include "facile/world/heightmap.hpp"

#include <iostream>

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
  std::cout << "ok\n";
  return 0;
}
