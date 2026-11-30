#pragma once

#include "facile/core/paletted.hpp"
#include "facile/core/position.hpp"

#include <cstdint>
#include <vector>

namespace facile::world {

using BlockStateId = std::uint32_t;
inline constexpr BlockStateId kAirBlockState = 0;

// Section scaffold (16x16x16) backed by Horizon-ported PalettedContainer block-state storage.
class ChunkSection {
public:
  static constexpr int kSize = 16;
  static constexpr int kVolume = kSize * kSize * kSize;
  static constexpr std::uint8_t kGlobalBits = 15; // global palette width for block-state registry sizes

  ChunkSection()
      : blocks_(facile::core::PalettedStrategy::blocks(kGlobalBits), kAirBlockState) {}

  [[nodiscard]] BlockStateId get(int x, int y, int z) const { return blocks_.get(index(x, y, z)); }

  void set(int x, int y, int z, BlockStateId state) { set_checked(x, y, z, state); }

  void set_checked(int x, int y, int z, BlockStateId state) {
    const std::size_t idx = index(x, y, z);
    const BlockStateId old = blocks_.set(idx, state);
    if (old == state) return;
    if (old == kAirBlockState && state != kAirBlockState) ++non_air_;
    if (old != kAirBlockState && state == kAirBlockState) --non_air_;
  }

  [[nodiscard]] bool is_empty() const { return non_air_ == 0; }
  [[nodiscard]] std::uint16_t non_air_count() const { return non_air_; }
  [[nodiscard]] const facile::core::PalettedContainer& blocks() const { return blocks_; }

private:
  [[nodiscard]] static constexpr std::size_t index(int x, int y, int z) {
    // YZX layout common in section storage; keep explicit for future parity work.
    return static_cast<std::size_t>((y * kSize + z) * kSize + x);
  }

  facile::core::PalettedContainer blocks_;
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
