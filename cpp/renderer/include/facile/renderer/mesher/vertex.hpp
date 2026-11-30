#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>

namespace facile::renderer::mesher {

// Set on a terrain vertex's sprite layer when its texture alpha must be ignored.
// Rust: mesher.rs `pub const OPAQUE_LAYER: u16 = 1 << 15;`
inline constexpr std::uint16_t OPAQUE_LAYER = 1u << 15;

// Fixed-point steps per unit of TerrainVertex UVs, which span [0, 2).
inline constexpr float UV_STEPS = 32768.0F;

// `v.round().clamp(0.0, 65535.0) as u16`, without the `roundf` call x86-64's
// baseline instruction set makes of `f32::round`: clamped first (the same
// result), the fraction is exact below 2^23, and every float above is whole.
[[nodiscard]] inline std::uint16_t round_to_u16(float v) {
  v = std::clamp(v, 0.0F, 65535.0F);
  const auto whole = static_cast<std::uint32_t>(v);
  return static_cast<std::uint16_t>(
      whole + static_cast<std::uint32_t>((v - static_cast<float>(whole)) >= 0.5F));
}

// GPU mesh vertex, matching Rust mesher::TerrainVertex (repr(C), Pod, 24 bytes).
struct TerrainVertex {
  // Section-relative position.
  std::array<float, 3> pos{0.0F, 0.0F, 0.0F};
  // UV within the sprite, UV_STEPS per unit.
  std::array<std::uint16_t, 2> uv{0, 0};
  // Sprite array layer, with OPAQUE_LAYER for opaque leaves/quads over opaque texels.
  std::uint16_t layer = 0;
  // Smooth light, 16x fixed point: sky in low byte, block in high byte.
  std::uint16_t light = 0;
  // RGBA8: tint multiplied by directional shade and ambient occlusion.
  std::uint32_t color = 0;

  TerrainVertex() = default;

  TerrainVertex(std::array<float, 3> pos_, std::array<std::uint16_t, 2> uv_, std::uint16_t layer_,
                std::uint16_t light_, std::uint32_t color_)
      : pos(pos_), uv(uv_), layer(layer_), light(light_), color(color_) {}

  [[nodiscard]] static TerrainVertex make(std::array<float, 3> pos_, std::array<float, 2> uv_,
                                          std::uint16_t layer_, std::uint32_t color_,
                                          std::uint16_t light_) {
    TerrainVertex v;
    v.pos = pos_;
    v.uv = {round_to_u16(uv_[0] * UV_STEPS), round_to_u16(uv_[1] * UV_STEPS)};
    v.layer = layer_;
    v.light = light_;
    v.color = color_;
    return v;
  }

  [[nodiscard]] bool operator==(const TerrainVertex& o) const = default;
};

static_assert(sizeof(TerrainVertex) == 24, "TerrainVertex must match Rust repr(C) layout");

// The source a packed terrain vertex came from.
struct TerrainSource {
  std::uint32_t state = 0;
  std::uint32_t cell = 0;

  [[nodiscard]] bool operator==(const TerrainSource& o) const = default;
};

static_assert(sizeof(TerrainSource) == 8, "TerrainSource must match Rust repr(C) layout");

} // namespace facile::renderer::mesher
