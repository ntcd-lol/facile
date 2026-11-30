#include "facile/world/chunk_status.hpp"

#include <iostream>

int main() {
  using namespace facile::world;
  if (kChunkStatusAll.size() != 10) return 1;
  if (chunk_status_index(ChunkStatus::Full) != 9) return 1;
  if (chunk_status_parent(ChunkStatus::Full) != ChunkStatus::Spawn) return 1;
  if (chunk_status_parent(ChunkStatus::Empty) != ChunkStatus::Empty) return 1;
  if (chunk_status_name(ChunkStatus::Terrain) != "minecraft:terrain") return 1;
  // parse
  if (chunk_status_parse("minecraft:full") != ChunkStatus::Full) return 1;
  if (chunk_status_parse("full") != ChunkStatus::Full) return 1;
  if (chunk_status_parse(":full") != ChunkStatus::Full) return 1;
  if (chunk_status_parse("other:full").has_value()) return 1;
  if (chunk_status_parse("minecraft:nope").has_value()) return 1;
  if (chunk_status_by_name("nope") != ChunkStatus::Empty) return 1;
  if (!chunk_status_is_level_chunk(ChunkStatus::Full) || chunk_status_is_level_chunk(ChunkStatus::Spawn)) return 1;
  // nbt round trip
  auto tag = chunk_status_to_nbt(ChunkStatus::Light);
  if (chunk_status_from_nbt(tag) != ChunkStatus::Light) { std::cerr << "nbt\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
