#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

namespace facile::core {

struct ChunkPos;

struct BlockPos {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t z = 0;

  constexpr BlockPos() = default;
  constexpr BlockPos(std::int32_t x_, std::int32_t y_, std::int32_t z_) : x(x_), y(y_), z(z_) {}

  friend constexpr bool operator==(const BlockPos&, const BlockPos&) = default;

  // Values outside signed 26/12/26-bit ranges are truncated as in vanilla.
  [[nodiscard]] constexpr std::int64_t pack() const {
    const auto xu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) & 0x3FFFFFFULL;
    const auto zu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) & 0x3FFFFFFULL;
    const auto yu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(y)) & 0xFFFULL;
    return static_cast<std::int64_t>((xu << 38) | (zu << 12) | yu);
  }

  [[nodiscard]] static constexpr BlockPos unpack(std::int64_t value) {
    const std::int32_t ux = static_cast<std::int32_t>(value >> 38);
    const std::int32_t uy = static_cast<std::int32_t>((value << 52) >> 52);
    const std::int32_t uz = static_cast<std::int32_t>((value << 26) >> 38);
    return BlockPos{ux, uy, uz};
  }

  [[nodiscard]] constexpr BlockPos offset(std::int32_t dx, std::int32_t dy, std::int32_t dz) const {
    return BlockPos{
        static_cast<std::int32_t>(static_cast<std::uint32_t>(x) + static_cast<std::uint32_t>(dx)),
        static_cast<std::int32_t>(static_cast<std::uint32_t>(y) + static_cast<std::uint32_t>(dy)),
        static_cast<std::int32_t>(static_cast<std::uint32_t>(z) + static_cast<std::uint32_t>(dz))};
  }

  [[nodiscard]] constexpr ChunkPos chunk() const;

  // Section update packet coordinate: X in bits 8..11, Z in 4..7, Y in 0..3.
  [[nodiscard]] constexpr std::uint16_t section_relative() const {
    return static_cast<std::uint16_t>(((x & 15) << 8) | ((z & 15) << 4) | (y & 15));
  }

  // Block-state container index: Y in 8..11, Z in 4..7, X in 0..3.
  [[nodiscard]] constexpr std::size_t section_index() const {
    return static_cast<std::size_t>(((y & 15) << 8) | ((z & 15) << 4) | (x & 15));
  }
};

struct SectionPos {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t z = 0;

  constexpr SectionPos() = default;
  constexpr SectionPos(std::int32_t x_, std::int32_t y_, std::int32_t z_) : x(x_), y(y_), z(z_) {}
  friend constexpr bool operator==(const SectionPos&, const SectionPos&) = default;

  [[nodiscard]] constexpr std::int64_t pack() const {
    const auto xu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) & 0x3FFFFFULL;
    const auto zu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) & 0x3FFFFFULL;
    const auto yu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(y)) & 0xFFFFFULL;
    return static_cast<std::int64_t>((xu << 42) | (zu << 20) | yu);
  }

  [[nodiscard]] static constexpr SectionPos unpack(std::int64_t value) {
    const std::int32_t ux = static_cast<std::int32_t>(value >> 42);
    const std::int32_t uy = static_cast<std::int32_t>((value << 44) >> 44);
    const std::int32_t uz = static_cast<std::int32_t>((value << 22) >> 42);
    return SectionPos{ux, uy, uz};
  }

  [[nodiscard]] constexpr BlockPos relative_to_block(std::uint16_t relative) const {
    return BlockPos{
        (x << 4) + static_cast<std::int32_t>((relative >> 8) & 15),
        (y << 4) + static_cast<std::int32_t>(relative & 15),
        (z << 4) + static_cast<std::int32_t>((relative >> 4) & 15),
    };
  }
};

struct ChunkPos {
  std::int32_t x = 0;
  std::int32_t z = 0;

  constexpr ChunkPos() = default;
  constexpr ChunkPos(std::int32_t x_, std::int32_t z_) : x(x_), z(z_) {}
  friend constexpr bool operator==(const ChunkPos&, const ChunkPos&) = default;

  [[nodiscard]] constexpr std::int64_t pack() const {
    const auto xu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x));
    const auto zu = static_cast<std::uint64_t>(static_cast<std::uint32_t>(z));
    return static_cast<std::int64_t>(xu | (zu << 32));
  }

  [[nodiscard]] static constexpr ChunkPos unpack(std::int64_t value) {
    return ChunkPos{static_cast<std::int32_t>(static_cast<std::uint32_t>(value & 0xFFFFFFFFULL)),
                    static_cast<std::int32_t>(static_cast<std::uint32_t>((static_cast<std::uint64_t>(value) >> 32)))};
  }

  [[nodiscard]] constexpr ChunkPos region() const { return ChunkPos{x >> 5, z >> 5}; }
  [[nodiscard]] constexpr std::pair<std::uint8_t, std::uint8_t> region_local() const {
    return {static_cast<std::uint8_t>(x & 31), static_cast<std::uint8_t>(z & 31)};
  }
};

[[nodiscard]] constexpr SectionPos section_of(const BlockPos& p) {
  return SectionPos{p.x >> 4, p.y >> 4, p.z >> 4};
}

constexpr ChunkPos BlockPos::chunk() const { return ChunkPos{x >> 4, z >> 4}; }

} // namespace facile::core

namespace std {
template <> struct hash<facile::core::BlockPos> {
  std::size_t operator()(const facile::core::BlockPos& p) const noexcept {
    // Simple mix; sufficient for bootstrap containers.
    auto h = std::hash<std::int64_t>{}(p.pack());
    return h;
  }
};
template <> struct hash<facile::core::ChunkPos> {
  std::size_t operator()(const facile::core::ChunkPos& p) const noexcept {
    return std::hash<std::int64_t>{}(p.pack());
  }
};
template <> struct hash<facile::core::SectionPos> {
  std::size_t operator()(const facile::core::SectionPos& p) const noexcept {
    return std::hash<std::int64_t>{}(p.pack());
  }
};
} // namespace std
