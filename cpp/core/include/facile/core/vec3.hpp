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
  constexpr Vec3 operator-() const { return {-x, -y, -z}; }
  constexpr Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
  constexpr Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }

  [[nodiscard]] constexpr double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
  [[nodiscard]] constexpr Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
  [[nodiscard]] double length_sq() const { return dot(*this); }
  [[nodiscard]] double length() const { return std::sqrt(length_sq()); }
  // Rust names
  [[nodiscard]] double length_squared() const { return length_sq(); }

  [[nodiscard]] constexpr Vec3 add_vector(const Vec3& o) const { return *this + o; }
  [[nodiscard]] constexpr Vec3 subtract(const Vec3& o) const { return *this - o; }
  [[nodiscard]] constexpr Vec3 vector_to(const Vec3& o) const { return o - *this; }
  [[nodiscard]] constexpr Vec3 scale(double s) const { return *this * s; }
  [[nodiscard]] constexpr Vec3 reverse() const { return *this * -1.0; }
  [[nodiscard]] constexpr Vec3 horizontal() const { return {x, 0.0, z}; }
  [[nodiscard]] double horizontal_distance_squared() const { return x * x + z * z; }
  [[nodiscard]] double horizontal_distance() const { return std::sqrt(horizontal_distance_squared()); }
  [[nodiscard]] double distance_squared(const Vec3& o) const { const double dx=x-o.x, dy=y-o.y, dz=z-o.z; return dx*dx+dy*dy+dz*dz; }
  [[nodiscard]] double distance(const Vec3& o) const { return std::sqrt(distance_squared(o)); }
  [[nodiscard]] Vec3 normalize() const { const double len=length(); return len < 9.999999747378752e-6 ? Vec3{0,0,0} : *this * (1.0/len); }
  [[nodiscard]] Vec3 lerp(const Vec3& o, double t) const { return {x + t*(o.x-x), y + t*(o.y-y), z + t*(o.z-z)}; }
  [[nodiscard]] Vec3 projected_on(const Vec3& o) const { const double ls=o.length_squared(); return ls==0.0 ? o : o.scale(dot(o)).scale(1.0/ls); }
  [[nodiscard]] bool closer_than(const Vec3& o, double dist) const { return distance_squared(o) < dist*dist; }
  [[nodiscard]] bool is_finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
  [[nodiscard]] Vec3 reverse_scale(double s) const { return *this * s; }
  // Java/Minecraft `lerp(amount,a,b)` uses a + amount*(b-a); member form provided above.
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
