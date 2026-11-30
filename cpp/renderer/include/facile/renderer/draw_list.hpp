#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace facile::renderer {

// GPU-independent presentation types. Draw lists are built from snapshots on
// the presentation thread and handed to the renderer without touching sim state.
struct DrawVertex {
  float position[2]{0.0F, 0.0F};
  float color[3]{0.0F, 0.0F, 0.0F};
};

struct ChunkView {
  std::int32_t x = 0;
  std::int32_t z = 0;
  std::uint64_t hash = 0;
  float average_height = 0.0F;  // 0 keeps the legacy hash-only color
};

struct Camera {
  float x = 0.0F;
  float z = 0.0F;
  float yaw = 0.0F;
  float zoom = 32.0F;             // vertical half-extent in world blocks
  float view_distance = 128.0F;  // world-space cull distance
};

struct DrawList {
  std::vector<DrawVertex> vertices;
  [[nodiscard]] std::size_t vertex_count() const { return vertices.size(); }
};

namespace detail {

[[nodiscard]] inline std::array<float, 3> chunk_color(std::uint64_t hash, float average_height = 0.0F) {
  const auto byte = [hash](int shift) {
    return static_cast<float>((hash >> shift) & 0xFFU) / 255.0F;
  };
  const std::array<float, 3> base{0.18F + byte(8) * 0.45F, 0.20F + byte(16) * 0.45F,
                                  0.28F + byte(24) * 0.45F};
  if (average_height <= 0.0F) return base;
  const float t = std::clamp((average_height - 60.0F) / 30.0F, 0.0F, 1.0F) * 0.3F;
  return {base[0] * (1.0F - t) + 0.12F * t, base[1] * (1.0F - t) + 0.55F * t,
          base[2] * (1.0F - t) + 0.16F * t};
}

} // namespace detail

// Top-down chunk tiles sorted by distance so overlapping quads have stable order.
[[nodiscard]] inline DrawList build_draw_list(std::span<const ChunkView> chunks, const Camera& camera,
                                              float aspect) {
  struct Candidate {
    const ChunkView* view;
    float sx;
    float sy;
    float distance_sq;
  };

  const float safe_zoom = camera.zoom > 1.0F ? camera.zoom : 32.0F;
  const float safe_aspect = aspect > 0.01F ? aspect : 1.0F;
  const float c = std::cos(camera.yaw);
  const float s = std::sin(camera.yaw);
  const float half_tile = 8.0F / safe_zoom;
  const float max_distance_sq = camera.view_distance * camera.view_distance;

  std::vector<Candidate> visible;
  visible.reserve(chunks.size());
  for (const ChunkView& chunk : chunks) {
    const float dx = static_cast<float>(chunk.x) * 16.0F + 8.0F - camera.x;
    const float dz = static_cast<float>(chunk.z) * 16.0F + 8.0F - camera.z;
    const float distance_sq = dx * dx + dz * dz;
    if (distance_sq > max_distance_sq) continue;

    const float rx = dx * c - dz * s;
    const float rz = dx * s + dz * c;
    const float sx = rx / (safe_zoom * safe_aspect);
    const float sy = rz / safe_zoom;
    if (std::abs(sx) - half_tile > 1.0F || std::abs(sy) - half_tile > 1.0F) continue;
    visible.push_back(Candidate{&chunk, sx, sy, distance_sq});
  }

  std::stable_sort(visible.begin(), visible.end(), [](const Candidate& a, const Candidate& b) {
    return a.distance_sq < b.distance_sq;
  });

  DrawList list;
  list.vertices.reserve(visible.size() * 6U);
  for (const Candidate& candidate : visible) {
    const auto [r, g, b] =
        detail::chunk_color(candidate.view->hash, candidate.view->average_height);
    const float x = candidate.sx;
    const float y = candidate.sy;
    const float hw = half_tile / safe_aspect;
    const float hh = half_tile;
    const std::array<DrawVertex, 6> quad{{
        {{x - hw, y - hh}, {r, g, b}}, {{x + hw, y - hh}, {r, g, b}}, {{x - hw, y + hh}, {r, g, b}},
        {{x - hw, y + hh}, {r, g, b}}, {{x + hw, y - hh}, {r, g, b}}, {{x + hw, y + hh}, {r, g, b}},
    }};
    list.vertices.insert(list.vertices.end(), quad.begin(), quad.end());
  }
  return list;
}

} // namespace facile::renderer
