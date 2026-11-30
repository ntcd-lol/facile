#pragma once

#include <cmath>
#include <cstdint>

namespace facile::core {

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;

  constexpr Vec3() = default;
  constexpr Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

  constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  constexpr Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }

  [[nodiscard]] constexpr double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
  [[nodiscard]] double length_sq() const { return dot(*this); }
  [[nodiscard]] double length() const { return std::sqrt(length_sq()); }
};

struct AABB {
  double min_x = 0, min_y = 0, min_z = 0;
  double max_x = 0, max_y = 0, max_z = 0;

  constexpr AABB() = default;
  constexpr AABB(double minx, double miny, double minz, double maxx, double maxy, double maxz)
      : min_x(minx), min_y(miny), min_z(minz), max_x(maxx), max_y(maxy), max_z(maxz) {}

  [[nodiscard]] constexpr bool intersects(const AABB& o) const {
    return min_x < o.max_x && max_x > o.min_x && min_y < o.max_y && max_y > o.min_y && min_z < o.max_z &&
           max_z > o.min_z;
  }

  [[nodiscard]] constexpr AABB offset(double dx, double dy, double dz) const {
    return {min_x + dx, min_y + dy, min_z + dz, max_x + dx, max_y + dy, max_z + dz};
  }
};

} // namespace facile::core
