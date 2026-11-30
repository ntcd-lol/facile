#pragma once

#include "facile/core/terrain_vertex.hpp"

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
  float average_height = 0.0F; // 0 keeps the legacy hash-only color
  std::span<const facile::core::TerrainVertex> mesh;
};

struct Camera {
  float x = 0.0F;
  float z = 0.0F;
  float y = 64.0F;
  float yaw = 0.0F;
  float pitch = 0.0F;
  float zoom = 32.0F;           // top-down vertical half-extent in world blocks
  float view_distance = 128.0F; // world-space cull distance
  float fov_y_degrees = 70.0F;
};

struct DrawList {
  std::vector<DrawVertex> vertices;
  [[nodiscard]] std::size_t vertex_count() const { return vertices.size(); }
};

namespace detail {

[[nodiscard]] inline std::array<float, 3> chunk_color(std::uint64_t hash,
                                                      float average_height = 0.0F) {
  const auto byte = [hash](int shift) {
    return static_cast<float>((hash >> shift) & 0xFFU) / 255.0F;
  };
  const std::array<float, 3> base{0.18F + byte(8) * 0.45F, 0.20F + byte(16) * 0.45F,
                                  0.28F + byte(24) * 0.45F};
  if (average_height <= 0.0F)
    return base;
  const float t = std::clamp((average_height - 60.0F) / 30.0F, 0.0F, 1.0F) * 0.3F;
  return {base[0] * (1.0F - t) + 0.12F * t, base[1] * (1.0F - t) + 0.55F * t,
          base[2] * (1.0F - t) + 0.16F * t};
}

} // namespace detail

// Top-down chunk tiles sorted by distance so overlapping quads have stable order.
[[nodiscard]] inline DrawList build_draw_list(std::span<const ChunkView> chunks,
                                              const Camera& camera, float aspect) {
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
    if (distance_sq > max_distance_sq)
      continue;

    const float rx = dx * c - dz * s;
    const float rz = dx * s + dz * c;
    const float sx = rx / (safe_zoom * safe_aspect);
    const float sy = rz / safe_zoom;
    if (std::abs(sx) - half_tile > 1.0F || std::abs(sy) - half_tile > 1.0F)
      continue;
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
        {{x - hw, y - hh}, {r, g, b}},
        {{x + hw, y - hh}, {r, g, b}},
        {{x - hw, y + hh}, {r, g, b}},
        {{x - hw, y + hh}, {r, g, b}},
        {{x + hw, y - hh}, {r, g, b}},
        {{x + hw, y + hh}, {r, g, b}},
    }};
    list.vertices.insert(list.vertices.end(), quad.begin(), quad.end());
  }
  return list;
}

// Worker-generated surface meshes projected by the presentation thread. The
// renderer still receives only GPU-independent 2D vertices; camera maths and
// painter's-order sorting stay outside simulation state.
[[nodiscard]] inline DrawList build_terrain_draw_list(std::span<const ChunkView> chunks,
                                                      const Camera& camera, float aspect) {
  struct Projected {
    DrawVertex vertex;
    float depth = 0.0F;
  };
  struct Triangle {
    std::array<Projected, 3> corners;
    float depth = 0.0F;
  };

  const float safe_aspect = aspect > 0.01F ? aspect : 1.0F;
  const float fov_y = std::clamp(camera.fov_y_degrees, 20.0F, 120.0F) * 3.14159265358979323846F / 180.0F;
  const float tan_half_fov = std::tan(fov_y * 0.5F);
  const float safe_tan = tan_half_fov > 0.001F ? tan_half_fov : 0.5773503F;
  const float cy = std::cos(camera.yaw);
  const float sy = std::sin(camera.yaw);
  const float cp = std::cos(camera.pitch);
  const float sp = std::sin(camera.pitch);
  const float fx = sy * cp;
  const float fy = -sp;
  const float fz = cy * cp;
  const float rxv = cy;
  const float rzv = -sy;
  const float uxv = -sy * sp;
  const float uyv = cp;
  const float uzv = -cy * sp;
  const float near_plane = 0.15F;
  const float max_distance_sq = camera.view_distance * camera.view_distance;

  std::vector<Triangle> triangles;
  for (const ChunkView& chunk : chunks) {
    if (chunk.mesh.size() < 3U)
      continue;
    const float cx = static_cast<float>(chunk.x) * 16.0F + 8.0F - camera.x;
    const float cz = static_cast<float>(chunk.z) * 16.0F + 8.0F - camera.z;
    if (cx * cx + cz * cz > max_distance_sq)
      continue;

    struct ViewVert {
      float x = 0.0F, y = 0.0F, z = 0.0F, r = 0.0F, g = 0.0F, b = 0.0F;
    };
    const auto to_view = [&](const facile::core::TerrainVertex& v) {
      const float wx = v.x - camera.x;
      const float wy = v.y - camera.y;
      const float wz = v.z - camera.z;
      return ViewVert{wx * rxv + wz * rzv, wx * uxv + wy * uyv + wz * uzv,
                      wx * fx + wy * fy + wz * fz, v.r, v.g, v.b};
    };
    const auto project_view = [&](const ViewVert& v) {
      const float ndc_x = (v.x / v.z) / (safe_tan * safe_aspect);
      const float ndc_y = -(v.y / v.z) / safe_tan;
      return Projected{{{ndc_x, ndc_y}, {v.r, v.g, v.b}}, v.z};
    };
    const auto clip_near = [&](std::array<ViewVert, 3> in, std::array<ViewVert, 4>& out) {
      std::size_t out_count = 0;
      auto inside = [&](const ViewVert& v) { return v.z >= near_plane; };
      auto intersect = [&](const ViewVert& a, const ViewVert& b) {
        const float t = (near_plane - a.z) / (b.z - a.z);
        return ViewVert{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, near_plane,
                        a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
      };
      for (std::size_t e = 0; e < 3; ++e) {
        const ViewVert& cur = in[e];
        const ViewVert& nxt = in[(e + 1) % 3];
        const bool cur_in = inside(cur);
        const bool nxt_in = inside(nxt);
        if (cur_in && nxt_in) {
          if (out_count < 4) out[out_count++] = nxt;
        } else if (cur_in && !nxt_in) {
          if (out_count < 4) out[out_count++] = intersect(cur, nxt);
        } else if (!cur_in && nxt_in) {
          if (out_count < 4) out[out_count++] = intersect(cur, nxt);
          if (out_count < 4) out[out_count++] = nxt;
        }
      }
      return out_count;
    };

    for (std::size_t i = 0; i + 2U < chunk.mesh.size(); i += 3U) {
      const auto& a = chunk.mesh[i];
      const auto& b = chunk.mesh[i + 1U];
      const auto& d = chunk.mesh[i + 2U];
      const float ux = b.x - a.x;
      const float uy = b.y - a.y;
      const float uz = b.z - a.z;
      const float vx = d.x - a.x;
      const float vy = d.y - a.y;
      const float vz = d.z - a.z;
      const float nx = uy * vz - uz * vy;
      const float ny = uz * vx - ux * vz;
      const float nz = ux * vy - uy * vx;
      const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
      const float shade =
          0.55F + 0.45F * (nlen > 0.0F ? std::clamp(std::abs(ny) / nlen, 0.0F, 1.0F) : 0.0F);

      std::array<ViewVert, 4> clipped{};
      const std::size_t count = clip_near({to_view(a), to_view(b), to_view(d)}, clipped);
      if (count < 3)
        continue;

      const auto emit = [&](const ViewVert& v0, const ViewVert& v1, const ViewVert& v2) {
        std::array<Projected, 3> projected{{project_view(v0), project_view(v1), project_view(v2)}};
        const bool outside_x =
            std::all_of(projected.begin(), projected.end(),
                        [](const Projected& p) { return std::abs(p.vertex.position[0]) > 1.2F; });
        const bool outside_y =
            std::all_of(projected.begin(), projected.end(),
                        [](const Projected& p) { return std::abs(p.vertex.position[1]) > 1.2F; });
        if (outside_x || outside_y)
          return;
        for (Projected& p : projected) {
          p.vertex.color[0] *= shade;
          p.vertex.color[1] *= shade;
          p.vertex.color[2] *= shade;
        }
        triangles.push_back(Triangle{
            projected, (projected[0].depth + projected[1].depth + projected[2].depth) / 3.0F});
      };
      emit(clipped[0], clipped[1], clipped[2]);
      if (count == 4)
        emit(clipped[0], clipped[2], clipped[3]);
    }
  }

  // Painter's algorithm: larger view-space Z is farther from the camera.
  std::stable_sort(triangles.begin(), triangles.end(),
                   [](const Triangle& a, const Triangle& b) { return a.depth > b.depth; });

  DrawList list;
  list.vertices.reserve(triangles.size() * 3U);
  for (const Triangle& triangle : triangles) {
    for (const Projected& corner : triangle.corners)
      list.vertices.push_back(corner.vertex);
  }
  return list;
}

} // namespace facile::renderer
