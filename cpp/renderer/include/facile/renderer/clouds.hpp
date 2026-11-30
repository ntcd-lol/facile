#pragma once

#include "facile/renderer/sky_vertex.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <string_view>
#include <vector>

namespace facile::renderer::clouds {

// `EnvironmentAttributes.CLOUD_HEIGHT`'s default, and the overworld's `visual/cloud_height`.
inline constexpr double kCloudHeight = 192.33;

inline constexpr std::int64_t kSnapCells = 4;

// Whether the cloud color has any packed alpha (vanilla gates the clouds on it).
[[nodiscard]] inline bool has_color(float alpha) {
  const float clamped = std::clamp(alpha, 0.0F, 1.0F);
  return static_cast<std::uint8_t>(clamped * 255.0F) > 0;
}

// `LevelRenderer`: skip OFF clouds and colors with no packed alpha.
[[nodiscard]] inline bool visible(const char* mode, float alpha) {
  return std::string_view(mode) != "false" && has_color(alpha);
}

// `buildFlatCell`: bottom plane, in both windings for the culled cloud pipeline.
[[nodiscard]] inline std::array<std::array<std::array<float, 3>, 4>, 2>
flat_cell(float x, float z, float bottom) {
  const std::array<std::array<float, 3>, 4> p = {{
      {{x + 12.0F, bottom, z}},
      {{x + 12.0F, bottom, z + 12.0F}},
      {{x, bottom, z + 12.0F}},
      {{x, bottom, z}},
  }};
  return {p, std::array<std::array<float, 3>, 4>{p[3], p[2], p[1], p[0]}};
}

// Direction order is DOWN, UP, NORTH, SOUTH, WEST, EAST; inward faces use bits 6..12.
[[nodiscard]] inline std::uint16_t face_mask(std::int32_t x, std::int32_t z, float bottom,
                                             std::array<bool, 4> empty) {
  std::uint16_t mask = 0;
  if (bottom <= 0.0F) {
    mask |= static_cast<std::uint16_t>(1u << 1);
  }
  if (bottom + 4.0F >= 0.0F) {
    mask |= static_cast<std::uint16_t>(1u << 0);
  }
  const std::array<bool, 4> visible_dirs = {z > 0, z < 0, x > 0, x < 0};
  for (std::size_t i = 0; i < 4; ++i) {
    if (empty[i] && visible_dirs[i]) {
      mask |= static_cast<std::uint16_t>(1u << (static_cast<unsigned>(i) + 2u));
    }
  }
  if (std::abs(x) <= 1 && std::abs(z) <= 1) {
    mask |= static_cast<std::uint16_t>(63u << 6);
  }
  return mask;
}

// Exterior faces first, then reversed interior faces, in vanilla emission order.
[[nodiscard]] inline std::vector<std::pair<std::uint8_t, bool>> faces(std::uint16_t mask) {
  std::vector<std::pair<std::uint8_t, bool>> out;
  for (std::uint8_t d : std::array<std::uint8_t, 6>{1, 0, 2, 3, 4, 5}) {
    if ((mask & static_cast<std::uint16_t>(1u << d)) != 0) {
      out.push_back({d, false});
    }
  }
  for (std::uint8_t d = 0; d < 6; ++d) {
    if ((mask & static_cast<std::uint16_t>(1u << (static_cast<unsigned>(d) + 6u))) != 0) {
      out.push_back({d, true});
    }
  }
  return out;
}

// `CloudRenderer.prepare`: the cell radius for the Cloud Distance option
// (in chunks), independent of the render distance.
[[nodiscard]] inline std::int32_t radius_cells(std::int32_t cloud_range_chunks) {
  return static_cast<std::int32_t>(
      std::ceil(static_cast<float>(cloud_range_chunks * 16) / 12.0F));
}

struct CellIter {
  std::int32_t radius = 0;
  std::int32_t ring = 0;
  std::int32_t x = 0;
  std::optional<std::int32_t> pending_z;

  explicit CellIter(std::int32_t r = 0) : radius(r), ring(0), x(0), pending_z(std::nullopt) {}

  [[nodiscard]] std::optional<std::pair<std::int32_t, std::int32_t>> next() {
    if (pending_z.has_value()) {
      const std::int32_t z = *pending_z;
      pending_z.reset();
      const std::int32_t cx = x;
      ++x;
      return std::make_pair(cx, z);
    }
    const std::int32_t r2 = radius * radius;
    while (ring <= 2 * radius) {
      const std::int32_t min_abs = ring - radius;
      while (x <= ring) {
        if (min_abs > 0 && x > -min_abs && x < min_abs) {
          x = min_abs;
        }
        const std::int32_t cx = x;
        const std::int32_t z = ring - std::abs(cx);
        if (z <= radius && cx * cx + z * z <= r2) {
          if (z != 0) {
            pending_z = z;
            return std::make_pair(cx, -z);
          }
          ++x;
          return std::make_pair(cx, 0);
        }
        ++x;
      }
      ++ring;
      x = -ring;
    }
    return std::nullopt;
  }
};

// CloudRenderer builds cells in expanding Manhattan rings, nearest first.
[[nodiscard]] inline CellIter cells(std::int32_t radius) { return CellIter(radius); }

[[nodiscard]] inline std::vector<std::pair<std::int32_t, std::int32_t>> cells_vec(std::int32_t radius) {
  std::vector<std::pair<std::int32_t, std::int32_t>> out;
  CellIter it(radius);
  while (auto n = it.next()) {
    out.push_back(*n);
  }
  return out;
}

[[nodiscard]] inline double drift(std::int64_t time, double partial_tick, std::uint32_t width) {
  const std::int64_t period = static_cast<std::int64_t>(width) * 400;
  const std::int64_t rem = ((time % period) + period) % period;
  return static_cast<double>(rem) + partial_tick;
}

struct Texture {
  std::uint32_t w = 0;
  std::uint32_t h = 0;
  std::vector<bool> cells;
};

struct Input {
  const Texture* texture = nullptr;
  std::array<float, 2> uv{};
  std::array<double, 3> camera{};
  std::int64_t time = 0;
  double partial_tick = 0.0;
  std::int32_t range = 0;
  bool fast = false;
  std::array<float, 4> color{};
};

struct Uniform {
  std::array<float, 4> offset{};
  std::array<std::array<float, 4>, 4> colors{};

  friend bool operator==(const Uniform&, const Uniform&) = default;
};

struct MeshKey {
  std::int64_t cell_x = 0;
  std::int64_t cell_z = 0;
  std::int32_t radius = 0;
  bool fast = false;
  bool top = false;
  bool bottom = false;
  std::int32_t sub_x = 0;
  std::int32_t sub_z = 0;

  friend bool operator==(const MeshKey&, const MeshKey&) = default;
};

[[nodiscard]] inline std::pair<MeshKey, Uniform> input_state(const Input& input) {
  const auto& tex = *input.texture;
  const double offset = drift(input.time, input.partial_tick, tex.w);
  double x = input.camera[0] + offset * 0.030000001;
  double z = input.camera[2] + 3.96;
  const double tw = static_cast<double>(tex.w) * 12.0;
  const double th = static_cast<double>(tex.h) * 12.0;
  x -= std::floor(x / tw) * tw;
  z -= std::floor(z / th) * th;
  const std::int64_t cell_x =
      static_cast<std::int64_t>(std::floor(x / 12.0)) / kSnapCells * kSnapCells;
  const std::int64_t cell_z =
      static_cast<std::int64_t>(std::floor(z / 12.0)) / kSnapCells * kSnapCells;
  const float bottom = static_cast<float>(kCloudHeight - input.camera[1]);
  const bool inside_layer = bottom <= 0.0F && bottom + 4.0F >= 0.0F;
  std::int32_t sub_x = 0;
  std::int32_t sub_z = 0;
  if (inside_layer) {
    sub_x = static_cast<std::int32_t>(std::floor(x / 12.0)) - static_cast<std::int32_t>(cell_x);
    sub_z = static_cast<std::int32_t>(std::floor(z / 12.0)) - static_cast<std::int32_t>(cell_z);
  }
  MeshKey key{};
  key.cell_x = cell_x;
  key.cell_z = cell_z;
  key.radius = radius_cells(input.range) + static_cast<std::int32_t>(kSnapCells);
  key.fast = input.fast;
  key.top = bottom <= 0.0F;
  key.bottom = bottom + 4.0F >= 0.0F;
  key.sub_x = sub_x;
  key.sub_z = sub_z;

  Uniform uniform{};
  const std::array<float, 4> shades = {1.0F, 0.7F, 0.8F, 0.9F};
  for (std::size_t i = 0; i < 4; ++i) {
    const float shade = shades[i];
    const std::array<float, 4> c = {
        std::clamp(input.color[0] * shade, 0.0F, 1.0F),
        std::clamp(input.color[1] * shade, 0.0F, 1.0F),
        std::clamp(input.color[2] * shade, 0.0F, 1.0F),
        std::clamp(input.color[3], 0.0F, 1.0F),
    };
    uniform.colors[i] = {
        static_cast<float>(static_cast<std::uint8_t>(c[0] * 255.0F)) / 255.0F,
        static_cast<float>(static_cast<std::uint8_t>(c[1] * 255.0F)) / 255.0F,
        static_cast<float>(static_cast<std::uint8_t>(c[2] * 255.0F)) / 255.0F,
        static_cast<float>(static_cast<std::uint8_t>(c[3] * 255.0F)) / 255.0F,
    };
  }
  uniform.offset = {
      -static_cast<float>(x - static_cast<double>(cell_x) * 12.0),
      bottom,
      -static_cast<float>(z - static_cast<double>(cell_z) * 12.0),
      0.0F,
  };
  return {key, uniform};
}

inline void push_quad(std::vector<SkyVertex>& vertices, const std::array<std::array<float, 3>, 4>& p,
                      std::uint32_t shade, std::array<std::int8_t, 4> normal,
                      std::array<float, 2> uv) {
  for (const auto& pos : p) {
    SkyVertex v{};
    v.normal[0] = normal[0];
    v.normal[1] = normal[1];
    v.normal[2] = normal[2];
    v.normal[3] = normal[3];
    v.pos[0] = pos[0];
    v.pos[1] = pos[1];
    v.pos[2] = pos[2];
    v.uv[0] = uv[0];
    v.uv[1] = uv[1];
    v.layer = 4;
    v.color = 0xFFFFFFFFu;
    v.light = shade;
    v.glint_uv[0] = 0.0F;
    v.glint_uv[1] = 0.0F;
    vertices.push_back(v);
  }
}

inline void emit_face(std::vector<SkyVertex>& vertices, std::size_t direction, bool inside, float x0,
                      float z0, std::array<float, 2> uv) {
  const float x1 = x0 + 12.0F;
  const float z1 = z0 + 12.0F;
  constexpr float kY0 = 0.0F;
  constexpr float kY1 = 4.0F;
  std::array<std::array<float, 3>, 4> p{};
  std::uint32_t shade = 0;
  std::array<std::int8_t, 4> normal{};
  switch (direction) {
  case 0:
    p = {{{{x1, kY0, z0}}, {{x1, kY0, z1}}, {{x0, kY0, z1}}, {{x0, kY0, z0}}}};
    shade = 1;
    normal = {0, -127, 0, 0};
    break;
  case 1:
    p = {{{{x0, kY1, z0}}, {{x0, kY1, z1}}, {{x1, kY1, z1}}, {{x1, kY1, z0}}}};
    shade = 0;
    normal = {0, 127, 0, 0};
    break;
  case 2:
    p = {{{{x0, kY0, z0}}, {{x0, kY1, z0}}, {{x1, kY1, z0}}, {{x1, kY0, z0}}}};
    shade = 2;
    normal = {0, 0, -127, 0};
    break;
  case 3:
    p = {{{{x1, kY0, z1}}, {{x1, kY1, z1}}, {{x0, kY1, z1}}, {{x0, kY0, z1}}}};
    shade = 2;
    normal = {0, 0, 127, 0};
    break;
  case 4:
    p = {{{{x0, kY0, z1}}, {{x0, kY1, z1}}, {{x0, kY1, z0}}, {{x0, kY0, z0}}}};
    shade = 3;
    normal = {-127, 0, 0, 0};
    break;
  default:
    p = {{{{x1, kY0, z0}}, {{x1, kY1, z0}}, {{x1, kY1, z1}}, {{x1, kY0, z1}}}};
    shade = 3;
    normal = {127, 0, 0, 0};
    break;
  }
  if (inside) {
    const std::array<std::array<float, 3>, 4> rev = {p[3], p[2], p[1], p[0]};
    const std::array<std::int8_t, 4> rev_normal = {
        static_cast<std::int8_t>(-normal[0]),
        static_cast<std::int8_t>(-normal[1]),
        static_cast<std::int8_t>(-normal[2]),
        static_cast<std::int8_t>(-normal[3]),
    };
    push_quad(vertices, rev, shade, rev_normal, uv);
  } else {
    push_quad(vertices, p, shade, normal, uv);
  }
}

inline void emit_faces(std::vector<SkyVertex>& vertices, std::uint16_t mask, float x0, float z0,
                       std::array<float, 2> uv) {
  for (std::uint8_t d : std::array<std::uint8_t, 6>{1, 0, 2, 3, 4, 5}) {
    if ((mask & static_cast<std::uint16_t>(1u << d)) != 0) {
      emit_face(vertices, d, false, x0, z0, uv);
    }
  }
  if ((mask >> 6) != 0) {
    for (std::uint8_t d = 0; d < 6; ++d) {
      if ((mask & static_cast<std::uint16_t>(1u << (static_cast<unsigned>(d) + 6u))) != 0) {
        emit_face(vertices, d, true, x0, z0, uv);
      }
    }
  }
}

inline void emit_flat_cell(std::vector<SkyVertex>& vertices, float x0, float z0,
                           std::array<float, 2> uv) {
  const float x1 = x0 + 12.0F;
  const float z1 = z0 + 12.0F;
  const std::array<std::array<float, 3>, 4> p = {
      {{x1, 0.0F, z0}, {x1, 0.0F, z1}, {x0, 0.0F, z1}, {x0, 0.0F, z0}}};
  push_quad(vertices, p, 0, {0, 0, 0, 0}, uv);
  push_quad(vertices, {p[3], p[2], p[1], p[0]}, 0, {0, 0, 0, 0}, uv);
}


struct Mesh {
  std::optional<MeshKey> key;
  std::vector<std::pair<std::int32_t, std::int32_t>> cells;
  std::optional<std::int32_t> cached_radius;
  std::vector<SkyVertex> vertices;

  [[nodiscard]] std::pair<bool, Uniform> prepare(const Input& input) {
    const auto [k, uniform] = input_state(input);
    if (key.has_value() && *key == k) {
      return {false, uniform};
    }
    if (!cached_radius.has_value() || *cached_radius != k.radius) {
      cells = cells_vec(k.radius);
      cached_radius = k.radius;
    }
    vertices.clear();

    const auto& tex = *input.texture;
    const std::int64_t w_i64 = static_cast<std::int64_t>(tex.w);
    const std::int64_t h_i64 = static_cast<std::int64_t>(tex.h);
    const auto filled = [&](std::int64_t cx, std::int64_t cz) -> bool {
      const std::int64_t rz = ((cz % h_i64) + h_i64) % h_i64;
      const std::int64_t rx = ((cx % w_i64) + w_i64) % w_i64;
      return static_cast<bool>(tex.cells[static_cast<std::size_t>(rz * w_i64 + rx)]);
    };

    for (const auto& [dx, dz] : cells) {
      const std::int64_t dx_i64 = static_cast<std::int64_t>(dx);
      const std::int64_t dz_i64 = static_cast<std::int64_t>(dz);
      const std::int64_t cx = k.cell_x + dx_i64;
      const std::int64_t cz = k.cell_z + dz_i64;
      if (!filled(cx, cz)) {
        continue;
      }
      const float x0 = static_cast<float>(dx) * 12.0F;
      const float z0 = static_cast<float>(dz) * 12.0F;
      if (input.fast) {
        emit_flat_cell(vertices, x0, z0, input.uv);
        continue;
      }
      const std::uint16_t mask = face_mask(
          dx - k.sub_x, dz - k.sub_z, uniform.offset[1],
          std::array<bool, 4>{!filled(cx, cz - 1), !filled(cx, cz + 1), !filled(cx - 1, cz),
                              !filled(cx + 1, cz)});
      emit_faces(vertices, mask, x0, z0, input.uv);
    }

    key = k;
    return {true, uniform};
  }
};

} // namespace facile::renderer::clouds
