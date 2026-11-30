#pragma once

#include "facile/renderer/sky_vertex.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace facile::renderer::end_sky {

inline constexpr std::uint32_t kVertices = 6 * 16 * 16 * 4;

namespace detail {

struct Mat4f {
  // Column-major, like glam.
  float m[16]{};

  static Mat4f identity() {
    Mat4f r{};
    r.m[0] = 1.0F;
    r.m[5] = 1.0F;
    r.m[10] = 1.0F;
    r.m[15] = 1.0F;
    return r;
  }

  static Mat4f rotation_x(float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    Mat4f r = identity();
    r.m[5] = c;
    r.m[6] = s;
    r.m[9] = -s;
    r.m[10] = c;
    return r;
  }

  static Mat4f rotation_z(float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    Mat4f r = identity();
    r.m[0] = c;
    r.m[1] = s;
    r.m[4] = -s;
    r.m[5] = c;
    return r;
  }

  [[nodiscard]] std::array<float, 3> transform_point3(const std::array<float, 3>& p) const {
    const float x = p[0];
    const float y = p[1];
    const float z = p[2];
    // Column-major: col0=m[0..3], col1=m[4..7], col2=m[8..11], col3=m[12..15]
    const float rx = m[0] * x + m[4] * y + m[8] * z + m[12];
    const float ry = m[1] * x + m[5] * y + m[9] * z + m[13];
    const float rz = m[2] * x + m[6] * y + m[10] * z + m[14];
    const float rw = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (rw == 1.0F || rw == 0.0F) {
      return {rx, ry, rz};
    }
    return {rx / rw, ry / rw, rz / rw};
  }
};

} // namespace detail

// SkyRenderer.buildEndSky: six faces of end_sky.png tiled 16 times,
// tinted 0x282828. The atlas does not wrap, so each face is 16x16 quads.
[[nodiscard]] inline std::vector<SkyVertex> vertices(std::array<float, 4> uv) {
  std::vector<SkyVertex> out;
  out.reserve(kVertices);
  constexpr float kFracPi2 = std::numbers::pi_v<float> * 0.5F;
  constexpr float kPi = std::numbers::pi_v<float>;
  const std::array<detail::Mat4f, 6> faces = {
      detail::Mat4f::identity(),
      detail::Mat4f::rotation_x(kFracPi2),
      detail::Mat4f::rotation_x(-kFracPi2),
      detail::Mat4f::rotation_x(kPi),
      detail::Mat4f::rotation_z(kFracPi2),
      detail::Mat4f::rotation_z(-kFracPi2),
  };
  const float step = 200.0F / 16.0F;
  for (const auto& pose : faces) {
    for (int a = 0; a < 16; ++a) {
      for (int b = 0; b < 16; ++b) {
        const float x0 = -100.0F + step * static_cast<float>(a);
        const float z0 = -100.0F + step * static_cast<float>(b);
        const float x1 = x0 + step;
        const float z1 = z0 + step;
        const std::array<std::array<float, 4>, 4> corners = {{
            {x0, z0, uv[0], uv[1]},
            {x0, z1, uv[0], uv[3]},
            {x1, z1, uv[2], uv[3]},
            {x1, z0, uv[2], uv[1]},
        }};
        for (const auto& corner : corners) {
          const auto p = pose.transform_point3({corner[0], -100.0F, corner[1]});
          SkyVertex v{};
          v.normal[0] = 0;
          v.normal[1] = 0;
          v.normal[2] = 0;
          v.normal[3] = 0;
          v.pos[0] = p[0];
          v.pos[1] = p[1];
          v.pos[2] = p[2];
          v.uv[0] = corner[2];
          v.uv[1] = corner[3];
          v.layer = 2;
          v.color = 0xFF282828u;
          v.light = 0;
          v.glint_uv[0] = 0.0F;
          v.glint_uv[1] = 0.0F;
          out.push_back(v);
        }
      }
    }
  }
  return out;
}

} // namespace facile::renderer::end_sky
