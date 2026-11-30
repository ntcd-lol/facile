#pragma once

#include "facile/core/random.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace facile::renderer::stars {

namespace detail {

struct Vec3f {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;

  constexpr Vec3f() = default;
  constexpr Vec3f(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

  [[nodiscard]] constexpr Vec3f operator+(const Vec3f& o) const { return {x + o.x, y + o.y, z + o.z}; }
  [[nodiscard]] constexpr Vec3f operator-(const Vec3f& o) const { return {x - o.x, y - o.y, z - o.z}; }
  [[nodiscard]] constexpr Vec3f operator-() const { return {-x, -y, -z}; }
  [[nodiscard]] constexpr Vec3f operator*(float s) const { return {x * s, y * s, z * s}; }
  [[nodiscard]] constexpr float dot(const Vec3f& o) const { return x * o.x + y * o.y + z * o.z; }
  [[nodiscard]] constexpr Vec3f cross(const Vec3f& o) const {
    return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
  }
  [[nodiscard]] float length() const { return std::sqrt(dot(*this)); }
  [[nodiscard]] float length_squared() const { return dot(*this); }
  [[nodiscard]] Vec3f normalize() const {
    const float recip = 1.0F / length();
    return *this * recip;
  }
  [[nodiscard]] Vec3f normalize_or(const Vec3f& fallback) const {
    const float lsq = length_squared();
    if (lsq > 0.0F) {
      const float recip = 1.0F / std::sqrt(lsq);
      return *this * recip;
    }
    return fallback;
  }
  [[nodiscard]] std::array<float, 3> to_array() const { return {x, y, z}; }
};

} // namespace detail

// `SkyRenderer.buildStars` with its fixed seed: up to 1500 quads on a sphere of
// radius 100, each turned to face the centre and spun about its own axis, as
// triangles (two per quad).
[[nodiscard]] inline std::vector<std::array<float, 3>> star_triangles() {
  facile::core::LegacyRandom random(10842);
  std::vector<std::array<float, 3>> out;
  out.reserve(1500 * 6);
  for (int i = 0; i < 1500; ++i) {
    const float x = random.next_float() * 2.0F - 1.0F;
    const float y = random.next_float() * 2.0F - 1.0F;
    const float z = random.next_float() * 2.0F - 1.0F;
    const float size = 0.15F + random.next_float() * 0.1F;
    const float l = x * x + y * y + z * z;
    if (l <= 0.010000001F || l >= 1.0F) {
      continue;
    }
    const detail::Vec3f center = detail::Vec3f{x, y, z}.normalize() * 100.0F;
    const float z_rot = static_cast<float>(random.next_double() * (2.0 * std::numbers::pi_v<double>));
    // Matrix3f.rotateTowards(-center, up).rotateZ(-zRot).
    const detail::Vec3f forward = -center.normalize();
    const detail::Vec3f right =
        detail::Vec3f{0.0F, 1.0F, 0.0F}.cross(forward).normalize_or(detail::Vec3f{1.0F, 0.0F, 0.0F});
    const detail::Vec3f up = forward.cross(right);
    const float s = std::sin(-z_rot);
    const float c = std::cos(-z_rot);
    const detail::Vec3f r2 = right * c + up * s;
    const detail::Vec3f u2 = up * c - right * s;
    const auto corner = [&](float a, float b) {
      return (center + r2 * a + u2 * b).to_array();
    };
    const std::array<std::array<float, 3>, 4> quad = {
        corner(size, -size),
        corner(size, size),
        corner(-size, size),
        corner(-size, -size),
    };
    out.push_back(quad[0]);
    out.push_back(quad[1]);
    out.push_back(quad[2]);
    out.push_back(quad[0]);
    out.push_back(quad[2]);
    out.push_back(quad[3]);
  }
  return out;
}

} // namespace facile::renderer::stars

