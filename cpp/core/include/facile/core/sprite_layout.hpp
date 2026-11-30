#pragma once

// Port of deterministic sprite layout/texture helpers from
// crates/horizon-client-render/src/sprites.rs: resampling, texture budget
// sizing, mipmap limit calculation, and LabPBR map shrinking.

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace facile::core::sprite_layout {

inline constexpr std::uint32_t kSpriteSize = 16;
inline constexpr std::uint64_t kDefaultTextureBudget = 256ull << 20;
inline constexpr std::uint64_t kLayersAtLeast = 1024;
inline constexpr std::array<std::uint8_t, 4> kFlatNormal{128, 128, 255, 255};
inline constexpr std::array<std::uint8_t, 4> kNoSpecular{0, 0, 0, 0};

[[nodiscard]] inline std::uint32_t side_within(std::uint32_t start, std::uint64_t layers, std::uint64_t bytes) {
  std::uint32_t size = std::max(start, kSpriteSize);
  // next_power_of_two
  if ((size & (size - 1)) != 0) {
    std::uint32_t p = 1;
    while (p < size) p <<= 1;
    size = p;
  }
  while (size > kSpriteSize &&
         layers * static_cast<std::uint64_t>(size) * static_cast<std::uint64_t>(size) * 4ull > bytes) {
    size /= 2;
  }
  return size;
}

[[nodiscard]] inline std::vector<std::uint8_t> resample(const std::uint8_t* frame, std::size_t frame_len,
                                                        std::uint32_t from, std::uint32_t to) {
  if (from == to) return std::vector<std::uint8_t>(frame, frame + frame_len);
  std::vector<std::uint8_t> out;
  out.reserve(static_cast<std::size_t>(to) * to * 4);
  for (std::uint32_t row = 0; row < to; ++row) {
    const std::uint32_t source_row = row * from / to;
    for (std::uint32_t column = 0; column < to; ++column) {
      const std::size_t offset =
          (static_cast<std::size_t>(source_row) * from + static_cast<std::size_t>(column * from / to)) * 4;
      out.insert(out.end(), frame + offset, frame + offset + 4);
    }
  }
  return out;
}

[[nodiscard]] inline std::vector<std::uint8_t> resample(const std::vector<std::uint8_t>& frame, std::uint32_t from,
                                                        std::uint32_t to) {
  return resample(frame.data(), frame.size(), from, to);
}

[[nodiscard]] inline std::pair<std::uint32_t, std::vector<std::uint8_t>> shrink_map(std::vector<std::uint8_t> frame,
                                                                                      std::uint32_t side,
                                                                                      std::uint32_t max_side) {
  if (side <= max_side || (side & (side - 1)) != 0 || (max_side & (max_side - 1)) != 0) {
    return {side, std::move(frame)};
  }
  return {max_side, resample(frame, side, max_side)};
}

[[nodiscard]] inline std::uint32_t sprite_mipmap_limit(std::uint32_t requested, std::uint32_t size,
                                                       std::uint32_t minimum, std::uint32_t available) {
  // Only the atlas native minimum determines how many resampling-only mips to skip.
  const std::uint32_t ratio = std::max(size / std::max(minimum, 1u), 1u);
  std::uint32_t upscale = 0;
  for (std::uint32_t r = ratio; r > 1; r >>= 1) ++upscale;
  const std::uint32_t sum = requested + upscale;
  const std::uint32_t cap = available > 0 ? available - 1 : 0;
  return std::min(sum, cap);
}

}  // namespace facile::core::sprite_layout
