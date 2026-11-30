#include "facile/world/chunk.hpp"

#include <iostream>

int main() {
  using namespace facile::world;
  using facile::core::BlockPos;
  using facile::core::ChunkPos;

  Chunk chunk(ChunkPos{1, -2});
  if (chunk.pos() != ChunkPos{1, -2}) return 1;
  if (chunk.get_block(BlockPos{1, 64, -2}) != kAirBlockState) return 1;
  chunk.set_block(BlockPos{1, 64, -2}, 42);
  if (chunk.get_block(BlockPos{1, 64, -2}) != 42) { std::cerr << "set/get failed\n"; return 1; }
  if (chunk.section(4).is_empty()) { std::cerr << "section should not be empty\n"; return 1; }
  chunk.set_block(BlockPos{1, 64, -2}, kAirBlockState);
  if (!chunk.section(4).is_empty()) { std::cerr << "section should be empty\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
