#pragma once

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "facile/core/packed_storage.hpp"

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

// Heightmap error.
struct HeightmapError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Chunk concept used by Heightmap::update/prime (Rust HeightmapChunk).
template <class C>
concept HeightmapChunkConcept = requires(const C& c, std::int32_t x, std::int32_t y, std::int32_t z) {
  { c.min_y() } -> std::convertible_to<std::int32_t>;
  { c.height() } -> std::convertible_to<std::int32_t>;
  { c.highest_section_y() } -> std::convertible_to<std::int32_t>;
  { c.block_state(x, y, z) } -> std::convertible_to<HeightmapState>;
};

// Packed column heights, ported from horizon-world Heightmap.
class Heightmap {
public:
  Heightmap(HeightmapType kind, std::int32_t min_y, std::int32_t height)
      : kind_(kind), min_y_(min_y), height_(height), data_(create_storage(min_y, height)) {}

  [[nodiscard]] HeightmapType kind() const { return kind_; }
  [[nodiscard]] std::int32_t min_y() const { return min_y_; }
  [[nodiscard]] std::int32_t height() const { return height_; }
  [[nodiscard]] const std::vector<std::uint64_t>& raw_data() const { return data_.words(); }

  [[nodiscard]] std::int32_t first_available(std::int32_t x, std::int32_t z) const {
    return static_cast<std::int32_t>(data_.get(index(x, z))) + min_y_;
  }
  [[nodiscard]] std::int32_t highest_taken(std::int32_t x, std::int32_t z) const { return first_available(x, z) - 1; }

  bool any_first_available_at_least(std::pair<std::int32_t, std::int32_t> xr,
                                    std::pair<std::int32_t, std::int32_t> zr, std::int32_t y) const {
    for (std::int32_t z = zr.first; z <= zr.second; ++z)
      for (std::int32_t x = xr.first; x <= xr.second; ++x)
        if (first_available(x, z) >= y) return true;
    return false;
  }

  // Caller writes new state to chunk before updating. Returns whether height changed.
  template <HeightmapChunkConcept C>
  bool update(const C& chunk, std::int32_t x, std::int32_t y, std::int32_t z, const HeightmapState& state) {
    check_chunk(chunk);
    const std::int32_t first = first_available(x, z);
    if (y <= first - 2) return false;
    if (heightmap_is_opaque(kind_, state)) {
      if (y >= first) { set_height(x, z, y + 1); return true; }
    } else if (y == first - 1) {
      std::int32_t scan_y = y - 1;
      while (scan_y >= min_y_) {
        if (heightmap_is_opaque(kind_, chunk.block_state(x, scan_y, z))) { set_height(x, z, scan_y + 1); return true; }
        scan_y -= 1;
      }
      set_height(x, z, min_y_);
      return true;
    }
    return false;
  }

  template <HeightmapChunkConcept C>
  void set_raw_data(const C& chunk, std::span<const std::uint64_t> words) {
    check_chunk(chunk);
    if (words.size() == data_.words().size()) {
      data_ = facile::core::PackedStorage::from_words(data_.bits(), 256, std::vector<std::uint64_t>(words.begin(), words.end()));
    } else {
      Heightmap* self = this;
      prime(chunk, std::span<Heightmap* const>(&self, 1));
    }
  }

  // Prime maps scanning X, then Z, then descending Y; unfound columns retain previous value.
  template <HeightmapChunkConcept C>
  static void prime(const C& chunk, std::span<Heightmap* const> maps) {
    if (maps.empty()) return;
    for (Heightmap* m : maps) m->check_chunk(chunk);
    const std::int32_t upper = chunk.highest_section_y() + 16;
    std::vector<std::size_t> remaining;
    for (std::int32_t x = 0; x < 16; ++x) {
      for (std::int32_t z = 0; z < 16; ++z) {
        remaining.clear();
        for (std::size_t i = 0; i < maps.size(); ++i) remaining.push_back(i);
        std::int32_t y = upper - 1;
        while (y >= chunk.min_y()) {
          const HeightmapState state = chunk.block_state(x, y, z);
          if (!state.is_air_block) {
            std::size_t i = 0;
            while (i < remaining.size()) {
              Heightmap* map = maps[remaining[i]];
              if (heightmap_is_opaque(map->kind_, state)) {
                map->set_height(x, z, y + 1);
                remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
              } else ++i;
            }
            if (remaining.empty()) break;
          }
          y -= 1;
        }
      }
    }
  }

private:
  static facile::core::PackedStorage create_storage(std::int32_t min_y, std::int32_t height) {
    if (min_y < -2032 || min_y > 2031 || height < 16 || height > 4064 || min_y % 16 != 0 || height % 16 != 0 || min_y + height > 2032)
      throw HeightmapError("InvalidBounds");
    const std::uint8_t bits = static_cast<std::uint8_t>(std::bit_width(static_cast<std::uint32_t>(height)));
    return facile::core::PackedStorage::create(bits, 256);
  }

  [[nodiscard]] static std::size_t index(std::int32_t x, std::int32_t z) {
    return static_cast<std::size_t>(x + z * 16);
  }

  void set_height(std::int32_t x, std::int32_t z, std::int32_t y) { data_.set(index(x, z), static_cast<std::uint32_t>(y - min_y_)); }

  template <HeightmapChunkConcept C> void check_chunk(const C& chunk) const {
    if (chunk.min_y() != min_y_ || chunk.height() != height_) throw HeightmapError("MismatchedChunk");
  }

  HeightmapType kind_;
  std::int32_t min_y_;
  std::int32_t height_;
  facile::core::PackedStorage data_;
};

inline constexpr std::array<HeightmapType, 4> kChunkStatusFinalHeightmaps = {
    HeightmapType::WorldSurface, HeightmapType::OceanFloor, HeightmapType::MotionBlocking, HeightmapType::MotionBlockingNoLeaves};

} // namespace facile::world
