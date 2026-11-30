#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

#include "facile/core/nbt.hpp"
#include "facile/world/heightmap.hpp"

namespace facile::world {

// Pinned generation-status identities and ordering, ported from horizon-world chunk_status.rs.
enum class ChunkStatus : std::uint8_t {
  Empty = 0,
  StructureStarts = 1,
  StructureReferences = 2,
  Biomes = 3,
  Terrain = 4,
  Features = 5,
  InitializeLight = 6,
  Light = 7,
  Spawn = 8,
  Full = 9,
};

inline constexpr std::array<ChunkStatus, 10> kChunkStatusAll = {
    ChunkStatus::Empty,           ChunkStatus::StructureStarts, ChunkStatus::StructureReferences,
    ChunkStatus::Biomes,          ChunkStatus::Terrain,         ChunkStatus::Features,
    ChunkStatus::InitializeLight, ChunkStatus::Light,           ChunkStatus::Spawn,
    ChunkStatus::Full,
};

inline constexpr int kChunkStatusMaxStructureDistance = 8;

[[nodiscard]] constexpr std::size_t chunk_status_index(ChunkStatus s) { return static_cast<std::size_t>(s); }

[[nodiscard]] constexpr ChunkStatus chunk_status_parent(ChunkStatus s) {
  const auto idx = chunk_status_index(s);
  return kChunkStatusAll[idx == 0 ? 0 : idx - 1];
}

[[nodiscard]] constexpr std::string_view chunk_status_name(ChunkStatus s) {
  switch (s) {
  case ChunkStatus::Empty: return "minecraft:empty";
  case ChunkStatus::StructureStarts: return "minecraft:structure_starts";
  case ChunkStatus::StructureReferences: return "minecraft:structure_references";
  case ChunkStatus::Biomes: return "minecraft:biomes";
  case ChunkStatus::Terrain: return "minecraft:terrain";
  case ChunkStatus::Features: return "minecraft:features";
  case ChunkStatus::InitializeLight: return "minecraft:initialize_light";
  case ChunkStatus::Light: return "minecraft:light";
  case ChunkStatus::Spawn: return "minecraft:spawn";
  case ChunkStatus::Full: return "minecraft:full";
  }
  return "minecraft:empty";
}

// Registry-codec lookup. Unknown/invalid identifiers return nullopt.
[[nodiscard]] inline std::optional<ChunkStatus> chunk_status_parse(std::string_view name) {
  std::string_view path = name;
  if (auto colon = name.find(':'); colon != std::string_view::npos) {
    const auto ns = name.substr(0, colon);
    if (ns != "" && ns != "minecraft") return std::nullopt;
    path = name.substr(colon + 1);
  }
  for (ChunkStatus s : kChunkStatusAll) {
    auto full = chunk_status_name(s);
    auto short_name = full.substr(full.find(':') + 1);
    if (short_name == path) return s;
  }
  return std::nullopt;
}

// Direct byName lookup with empty-status fallback.
[[nodiscard]] inline ChunkStatus chunk_status_by_name(std::string_view name) {
  return chunk_status_parse(name).value_or(ChunkStatus::Empty);
}

[[nodiscard]] inline bool chunk_status_is_level_chunk(ChunkStatus s) { return s == ChunkStatus::Full; }

// Heightmaps kept for a chunk at this status (Rust ChunkStatus::heightmaps).
inline constexpr std::array<HeightmapType, 2> kChunkStatusWorldgenHeightmaps = {HeightmapType::WorldSurfaceWg, HeightmapType::OceanFloorWg};

[[nodiscard]] inline std::span<const HeightmapType> chunk_status_heightmaps(ChunkStatus s) {
  if (static_cast<std::uint8_t>(s) >= static_cast<std::uint8_t>(ChunkStatus::Terrain)) {
    return std::span<const HeightmapType>(kChunkStatusFinalHeightmaps);
  }
  return std::span<const HeightmapType>(kChunkStatusWorldgenHeightmaps);
}

[[nodiscard]] inline facile::core::nbt::Tag chunk_status_to_nbt(ChunkStatus s) {
  return facile::core::nbt::Tag::string(std::string(chunk_status_name(s)));
}

[[nodiscard]] inline ChunkStatus chunk_status_from_nbt(const facile::core::nbt::Tag& tag) {
  if (tag.type() != facile::core::nbt::Type::String) throw std::invalid_argument("chunk status is not a string");
  const auto* s = std::get_if<std::string>(&tag.value);
  if (!s) throw std::invalid_argument("chunk status is not a string");
  auto parsed = chunk_status_parse(*s);
  if (!parsed) throw std::invalid_argument("unknown chunk status");
  return *parsed;
}

} // namespace facile::world
