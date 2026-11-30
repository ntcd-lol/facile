#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "facile/core/position.hpp"
#include "facile/world/compression.hpp"

namespace facile::world {

inline constexpr std::size_t kRegionSector = 4096;
inline constexpr std::size_t kRegionHeader = kRegionSector * 2;

// Anvil region filename `r.<x>.<z>.mca` -> region ChunkPos, ported from horizon-world region::position_from_path.
[[nodiscard]] inline facile::core::ChunkPos region_position_from_path(const std::string& filename) {
  // extract file_name
  auto name = filename;
  if (auto slash = name.find_last_of("/\\"); slash != std::string::npos) name = name.substr(slash + 1);
  // split on '.'
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    auto dot = name.find('.', start);
    if (dot == std::string::npos) { parts.push_back(name.substr(start)); break; }
    parts.push_back(name.substr(start, dot - start)); start = dot + 1;
  }
  if (parts.size() != 4 || parts[0] != "r" || parts[3] != "mca") throw std::invalid_argument("expected r.<x>.<z>.mca");
  auto parse_i32 = [](const std::string& s) -> std::int32_t {
    if (s.empty()) throw std::invalid_argument("invalid region coordinate");
    std::int64_t v = 0; bool neg=false; std::size_t i=0;
    if (s[0]=='-'){neg=true;i=1;} else if (s[0]=='+'){i=1;}
    if (i==s.size()) throw std::invalid_argument("invalid region coordinate");
    for (; i<s.size(); ++i){ if(s[i]<'0'||s[i]>'9') throw std::invalid_argument("invalid region coordinate"); v=v*10+(s[i]-'0'); }
    v = neg ? -v : v;
    if (v < -67108864 || v > 67108863) throw std::invalid_argument("region coordinate outside chunk coordinate range");
    return static_cast<std::int32_t>(v);
  };
  return facile::core::ChunkPos{parse_i32(parts[1]), parse_i32(parts[2])};
}

// slot within 32x32 region; chunk must belong to region.
[[nodiscard]] inline std::size_t region_slot(facile::core::ChunkPos region, facile::core::ChunkPos chunk) {
  if (chunk.region() != region) throw std::invalid_argument("chunk does not belong to this region");
  auto [x, z] = chunk.region_local();
  return static_cast<std::size_t>(x) + static_cast<std::size_t>(z) * 32;
}

[[nodiscard]] inline facile::core::ChunkPos region_position(facile::core::ChunkPos region, std::size_t index) {
  return facile::core::ChunkPos{region.x * 32 + static_cast<std::int32_t>(index % 32), region.z * 32 + static_cast<std::int32_t>(index / 32)};
}

} // namespace facile::world
