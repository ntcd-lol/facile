#include "facile/world/generation.hpp"

#include <cstdint>
#include <iostream>

namespace {

bool same_chunk(const facile::world::Chunk& a, const facile::world::Chunk& b) {
  for (int z = 0; z < 16; ++z) {
    for (int x = 0; x < 16; ++x) {
      for (int y = 60; y < 90; ++y) {
        if (a.get_block(facile::core::BlockPos{x, y, z}) !=
            b.get_block(facile::core::BlockPos{x, y, z})) {
          return false;
        }
      }
    }
  }
  return true;
}

} // namespace

int main() {
  using namespace facile;

  const world::OverworldGenerator gen(1234);
  const world::OverworldGenerator same_seed(1234);
  const world::OverworldGenerator other_seed(5678);

  const core::ChunkPos origin{0, 0};
  const world::ChunkSummary first = gen.summarize(origin);
  if (first.hash != same_seed.summarize(origin).hash) {
    std::cerr << "seed reproducibility\n";
    return 1;
  }
  if (first.hash == other_seed.summarize(origin).hash) {
    std::cerr << "seed changes terrain\n";
    return 2;
  }
  if (first.min_height > first.max_height || first.average_height < first.min_height ||
      first.average_height > first.max_height) {
    std::cerr << "summary bounds\n";
    return 3;
  }

  // A chunk is a pure function of (seed, position), independent of generation order.
  const world::Chunk a = gen.generate_chunk(origin);
  const world::Chunk b = gen.generate_chunk(origin);
  if (!same_chunk(a, b)) {
    std::cerr << "chunk independence\n";
    return 4;
  }
  const world::Chunk sibling = gen.generate_chunk(core::ChunkPos{1, 0});
  if (same_chunk(a, sibling)) {
    std::cerr << "neighbouring chunk differs\n";
    return 5;
  }

  // Surface layers must be grass over dirt over stone over air.
  const std::int32_t height = gen.column_height(3, 4);
  if (a.get_block(core::BlockPos{3, height, 4}) != world::kGrassState ||
      a.get_block(core::BlockPos{3, height - 1, 4}) != world::kDirtState ||
      a.get_block(core::BlockPos{3, height - 4, 4}) != world::kStoneState ||
      a.get_block(core::BlockPos{3, height + 1, 4}) != world::kAirState) {
    std::cerr << "surface layers\n";
    return 6;
  }

  const world::ChunkMesh mesh = gen.build_surface_mesh(origin);
  const world::ChunkMesh mesh_again = gen.build_surface_mesh(origin);
  if (mesh.vertex_count() == 0 || mesh.vertex_count() % 6 != 0 ||
      mesh.vertex_count() != mesh_again.vertex_count()) {
    std::cerr << "surface mesh\n";
    return 7;
  }
  for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
    const auto& lhs = mesh.vertices[i];
    const auto& rhs = mesh_again.vertices[i];
    if (lhs.x != rhs.x || lhs.y != rhs.y || lhs.z != rhs.z || lhs.r != rhs.r ||
        lhs.g != rhs.g || lhs.b != rhs.b) {
      std::cerr << "mesh reproducibility\n";
      return 8;
    }
  }

  std::cout << "ok height=" << height << " vertices=" << mesh.vertex_count() << "\n";
  return 0;
}
