#pragma once

namespace facile::core {

// Neutral surface-vertex POD shared by world generation, authoritative
// snapshots and presentation. It carries no ownership, so snapshots can copy
// worker-generated mesh data without exposing world types to the renderer.
struct TerrainVertex {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;
  float r = 0.0F;
  float g = 0.0F;
  float b = 0.0F;
};

} // namespace facile::core
