#pragma once

// Port of crates/horizon-client-render/src/border_render.rs: the world border
// wall (WorldBorderRenderer, WorldBorderRenderState): which border the camera
// is near, the wall's fade and status colour, the cached vertex buffer of the
// four walls, the scrolling texture transform and which walls are drawn. Kept
// free of GPU types so the parity fixture can compare every value with
// vanilla's renderer.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "facile/core/jmath.hpp"
#include "facile/renderer/worldborder.hpp"

namespace facile::renderer {

// WorldBorderRenderer.RENDERING_OFFSET.
inline constexpr double kBorderRenderOffset = 0.01;

// WorldBorderRenderState.
struct BorderRenderState {
  double min_x = 0.0;
  double max_x = 0.0;
  double min_z = 0.0;
  double max_z = 0.0;
  // BorderStatus.getColor, set only when the wall is visible.
  std::uint32_t tint = 0;
  double alpha = 0.0;

  [[nodiscard]] bool operator==(const BorderRenderState&) const = default;

  // closestBorder: the four walls by distance from (x, z), nearest first (a
  // stable sort of north, south, west, east), as Direction.get2DDataValue side
  // indices and distances.
  [[nodiscard]] std::array<std::pair<std::size_t, double>, 4> closest_border(double x, double z) const {
    std::array<std::pair<std::size_t, double>, 4> sides{{
        {2, z - min_z},
        {0, max_z - z},
        {1, x - min_x},
        {3, max_x - x},
    }};
    std::stable_sort(sides.begin(), sides.end(), [](const auto& a, const auto& b) {
      return java_double_compare(a.second, b.second) < 0;
    });
    return sides;
  }

  // Double.compare.
  [[nodiscard]] static int java_double_compare(double a, double b) {
    if (a < b) return -1;
    if (a > b) return 1;
    const auto bits = [](double v) -> std::int64_t {
      if (std::isnan(v)) return static_cast<std::int64_t>(0x7ff8'0000'0000'0000ULL);
      return std::bit_cast<std::int64_t>(v);
    };
    const std::int64_t ba = bits(a);
    const std::int64_t bb = bits(b);
    if (ba < bb) return -1;
    if (ba > bb) return 1;
    return 0;
  }
};

// WorldBorderRenderer.extract.
inline void extract_border(const WorldBorder& border, float partial, std::array<double, 3> camera,
                           double render_distance, BorderRenderState& state) {
  const auto [min_x, min_z, max_x, max_z] = border.bounds_at(partial);
  state.min_x = min_x;
  state.max_x = max_x;
  state.min_z = min_z;
  state.max_z = max_z;
  const double x = camera[0];
  const double z = camera[2];
  const bool deep_inside = x < max_x - render_distance && x > min_x + render_distance && z < max_z - render_distance &&
                           z > min_z + render_distance;
  const bool far_outside = x < min_x - render_distance || x > max_x + render_distance || z < min_z - render_distance ||
                           z > max_z + render_distance;
  if (!deep_inside && !far_outside) {
    const double alpha = 1.0 - border.distance(x, z) / render_distance;
    state.alpha = jclamp(facile::core::jmath::pow(alpha, 4.0), 0.0, 1.0);
    state.tint = status_color(border.status());
  } else {
    state.alpha = 0.0;
  }
}

// One POSITION_TEX vertex of the wall buffer: position relative to the buffer
// origin and texture coordinates.
using BorderVertex = std::array<float, 5>;

// What WorldBorderRenderer.prepareDynamicTransforms writes: the colour
// modulator, the model offset of the buffer origin from the camera and the
// texture matrix translation (both u and v).
struct BorderTransforms {
  std::array<float, 4> color{0.0F, 0.0F, 0.0F, 0.0F};
  std::array<float, 3> model_offset{0.0F, 0.0F, 0.0F};
  float texture_offset = 0.0F;

  [[nodiscard]] bool operator==(const BorderTransforms&) const = default;
};

// WorldBorderRenderer's cached wall buffer.
class BorderRenderer {
 public:
  // invalidate: rebuild on the next prepare (e.g. after a resource reload).
  void invalidate() { needs_rebuild_ = true; }

  // prepare: rebuilds the buffer when the border moved; returns whether the
  // wall is drawn this frame.
  bool prepare(const BorderRenderState& state, std::array<double, 3> camera, double render_distance, float depth_far) {
    if (state.alpha <= 0.0) return false;
    const float half_height = depth_far;
    const float v0 = static_cast<float>(-frac(camera[1] * 0.5));
    const float v1 = v0 + half_height;
    const std::array<double, 4> border{state.min_x, state.min_z, state.max_x, state.max_z};
    if (needs_rebuild_ || border != last_border_) {
      rebuild(state, render_distance, camera[2], camera[0], half_height, v1, v0);
    }
    return true;
  }

  // Whether the buffer was rebuilt since the last call (it must be uploaded again).
  [[nodiscard]] bool take_rebuilt() {
    const bool v = rebuilt_;
    rebuilt_ = false;
    return v;
  }

  // prepareDynamicTransforms at Util.getMillis() = millis.
  [[nodiscard]] BorderTransforms transforms(const BorderRenderState& state, std::array<double, 3> camera,
                                            std::int64_t millis) const {
    const auto channel = [&](std::uint32_t shift) -> float {
      return static_cast<float>((state.tint >> shift) & 0xFFu) / 255.0F;
    };
    const float offset = static_cast<float>(millis % 3000) / 3000.0F;
    return BorderTransforms{
        {channel(16), channel(8), channel(0), static_cast<float>(state.alpha)},
        {static_cast<float>(last_min_x_ - camera[0]), static_cast<float>(-camera[1]),
         static_cast<float>(last_min_z_ - camera[2])},
        offset,
    };
  }

  // draw: the walls within the render distance, nearest first, as side indices
  // into vertices() (four vertices each).
  [[nodiscard]] static std::vector<std::size_t> sides(const BorderRenderState& state, std::array<double, 3> camera,
                                                      double render_distance) {
    std::vector<std::size_t> out;
    for (const auto& [side, d] : state.closest_border(camera[0], camera[2])) {
      if (d < render_distance) out.push_back(side);
    }
    return out;
  }

  [[nodiscard]] const std::array<BorderVertex, 16>& vertices() const noexcept { return vertices_; }

 private:
  // Mth.floor(double).
  [[nodiscard]] static std::int32_t floor_i32(double v) {
    const auto i = static_cast<std::int32_t>(v);
    return v < static_cast<double>(i) ? i - 1 : i;
  }
  // Mth.ceil(double).
  [[nodiscard]] static std::int32_t ceil_i32(double v) {
    const auto i = static_cast<std::int32_t>(v);
    return v > static_cast<double>(i) ? i + 1 : i;
  }
  // Mth.frac(double).
  [[nodiscard]] static double frac(double v) { return v - std::floor(v); }

  // rebuildWorldBorderBuffer.
  void rebuild(const BorderRenderState& state, double render_distance, double camera_z, double camera_x, float h,
               float v1, float v0) {
    const double border_min_x = state.min_x + kBorderRenderOffset;
    const double border_max_x = state.max_x - kBorderRenderOffset;
    const double border_min_z = state.min_z + kBorderRenderOffset;
    const double border_max_z = state.max_z - kBorderRenderOffset;
    const double min_z = jmax(static_cast<double>(floor_i32(camera_z - render_distance)), border_min_z);
    const double max_z = jmin(static_cast<double>(ceil_i32(camera_z + render_distance)), border_max_z);
    const float u0z = static_cast<float>(floor_i32(min_z) & 1) * 0.5F;
    const float u1z = static_cast<float>(max_z - min_z) / 2.0F;
    const double min_x = jmax(static_cast<double>(floor_i32(camera_x - render_distance)), border_min_x);
    const double max_x = jmin(static_cast<double>(ceil_i32(camera_x + render_distance)), border_max_x);
    const float u0x = static_cast<float>(floor_i32(min_x) & 1) * 0.5F;
    const float u1x = static_cast<float>(max_x - min_x) / 2.0F;
    const float dx = static_cast<float>(max_x - min_x);
    const float dz = static_cast<float>(max_z - min_z);
    const float south = static_cast<float>(border_max_z - min_z);
    const float east = static_cast<float>(border_max_x - min_x);
    vertices_ = {{
        {{0.0F, -h, south, u0x, v1}},
        {{dx, -h, south, u1x + u0x, v1}},
        {{dx, h, south, u1x + u0x, v0}},
        {{0.0F, h, south, u0x, v0}},
        {{0.0F, -h, 0.0F, u0z, v1}},
        {{0.0F, -h, dz, u1z + u0z, v1}},
        {{0.0F, h, dz, u1z + u0z, v0}},
        {{0.0F, h, 0.0F, u0z, v0}},
        {{dx, -h, 0.0F, u0x, v1}},
        {{0.0F, -h, 0.0F, u1x + u0x, v1}},
        {{0.0F, h, 0.0F, u1x + u0x, v0}},
        {{dx, h, 0.0F, u0x, v0}},
        {{east, -h, dz, u0z, v1}},
        {{east, -h, 0.0F, u1z + u0z, v1}},
        {{east, h, 0.0F, u1z + u0z, v0}},
        {{east, h, dz, u0z, v0}},
    }};
    last_border_ = {state.min_x, state.min_z, state.max_x, state.max_z};
    last_min_x_ = min_x;
    last_min_z_ = min_z;
    needs_rebuild_ = false;
    rebuilt_ = true;
  }

  bool needs_rebuild_ = true;
  bool rebuilt_ = false;
  double last_min_x_ = 0.0;
  double last_min_z_ = 0.0;
  std::array<double, 4> last_border_{0.0, 0.0, 0.0, 0.0};
  // Four quads: south, west, north, east (get2DDataValue order).
  std::array<BorderVertex, 16> vertices_{};
};

}  // namespace facile::renderer
