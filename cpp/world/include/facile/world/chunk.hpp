#pragma once

#include "facile/core/position.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace facile::world {

using BlockStateId = std::uint32_t;
inline constexpr BlockStateId kAirBlockState = 0;

// Minimal section scaffold (16x16x16). Future: paletted containers, biome palette, light, etc.
class ChunkSection {
public:
  static constexpr int kSize = 16;
  static constexpr int kVolume = kSize * kSize * kSize;

  [[nodiscard]] BlockStateId get(int x, int y, int z) const {
    return blocks_[index(x, y, z)];
  }

  void set(int x, int y, int z, BlockStateId state) {
    blocks_[index(x, y, z)] = state;
    if (state != kAirBlockState) ++non_air_;
    else if (non_air_ > 0) --non_air_; // caller should use set_checked for exact accounting
  }

  void set_checked(int x, int y, int z, BlockStateId state) {
    auto& slot = blocks_[index(x, y, z)];
    if (slot == state) return;
    if (slot == kAirBlockState && state != kAirBlockState) ++non_air_;
    if (slot != kAirBlockState && state == kAirBlockState) --non_air_;
    slot = state;
  }

  [[nodiscard]] bool is_empty() const { return non_air_ == 0; }
  [[nodiscard]] std::uint16_t non_air_count() const { return non_air_; }

private:
  [[nodiscard]] static constexpr std::size_t index(int x, int y, int z) {
    // YZX layout common in section storage; keep explicit for future parity work.
    return static_cast<std::size_t>((y * kSize + z) * kSize + x);
  }

  std::array<BlockStateId, kVolume> blocks_{};
  std::uint16_t non_air_ = 0;
};

// Chunk scaffold: fixed vertical section range for bootstrap (-64..320 => 24 sections like overworld 26.3).
class Chunk {
public:
  static constexpr int kMinSectionY = -4;
  static constexpr int kMaxSectionY = 19; // inclusive
  static constexpr int kSectionCount = kMaxSectionY - kMinSectionY + 1;

  explicit Chunk(facile::core::ChunkPos pos = {}) : pos_(pos), sections_(kSectionCount) {}

  [[nodiscard]] facile::core::ChunkPos pos() const { return pos_; }
  [[nodiscard]] ChunkSection& section(int section_y) { return sections_.at(section_index(section_y)); }
  [[nodiscard]] const ChunkSection& section(int section_y) const { return sections_.at(section_index(section_y)); }

  [[nodiscard]] BlockStateId get_block(const facile::core::BlockPos& p) const {
    const int sy = p.y >> 4;
    if (sy < kMinSectionY || sy > kMaxSectionY) return kAirBlockState;
    return sections_[section_index(sy)].get(p.x & 15, p.y & 15, p.z & 15);
  }

  void set_block(const facile::core::BlockPos& p, BlockStateId state) {
    const int sy = p.y >> 4;
    if (sy < kMinSectionY || sy > kMaxSectionY) return;
    sections_[section_index(sy)].set_checked(p.x & 15, p.y & 15, p.z & 15, state);
  }

private:
  [[nodiscard]] static constexpr std::size_t section_index(int section_y) {
    return static_cast<std::size_t>(section_y - kMinSectionY);
  }

  facile::core::ChunkPos pos_{};
  std::vector<ChunkSection> sections_;
};

} // namespace facile::world
