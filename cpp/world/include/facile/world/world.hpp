#pragma once

#include "facile/core/position.hpp"

#include <cstdint>
#include <string_view>

namespace facile::world {

// Bootstrap world module scaffold for the C++ rewrite.
// Future: chunk storage, lighting, block states/entities, levels/dimensions, generation hooks.
struct WorldConfig {
  std::int32_t simulation_distance = 10;
  std::int32_t view_distance = 10;
};

class World {
public:
  explicit World(WorldConfig config = {}) : config_(config) {}

  [[nodiscard]] const WorldConfig& config() const { return config_; }
  [[nodiscard]] std::string_view status() const { return "scaffold"; }

  // Placeholder: will track loaded chunks/levels and integrate with controller-driven tick phases.
  [[nodiscard]] bool has_chunk(const facile::core::ChunkPos&) const { return false; }

private:
  WorldConfig config_{};
};

} // namespace facile::world
