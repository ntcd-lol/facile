#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <cstdint>

namespace facile::core {

// Java Math.min/max semantics for doubles (NaN propagation + -0.0 handling).
[[nodiscard]] inline double java_min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a == b) return std::signbit(a) ? a : b; // -0.0 min
  return a < b ? a : b;
}
[[nodiscard]] inline double java_max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a == b) return std::signbit(a) ? b : a; // +0.0 max
  return a > b ? a : b;
}

inline constexpr double kCollisionEpsilon = 1.0e-7;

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
  friend constexpr bool operator==(const Vec3&, const Vec3&) = default;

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

  // Rotation helpers (vanilla trig approximation; horizon-core uses quantized table).
  [[nodiscard]] Vec3 rotate_x(float angle) const { const double c=std::cos(angle), s=std::sin(angle); return {x, y*c + z*s, z*c - y*s}; }
  [[nodiscard]] Vec3 rotate_y(float angle) const { const double c=std::cos(angle), s=std::sin(angle); return {x*c + z*s, y, z*c - x*s}; }
  [[nodiscard]] Vec3 rotate_z(float angle) const { const double c=std::cos(angle), s=std::sin(angle); return {x*c + y*s, y*c - x*s, z}; }
  [[nodiscard]] Vec3 rotate_clockwise_90() const { return {-z, y, x}; }
  [[nodiscard]] Vec3 with_component(int axis, double value) const { Vec3 r=*this; if(axis==0)r.x=value; else if(axis==1)r.y=value; else r.z=value; return r; }
  [[nodiscard]] Vec3 align(bool ax, bool ay, bool az) const { return {ax?std::floor(x):x, ay?std::floor(y):y, az?std::floor(z):z}; }
  [[nodiscard]] std::array<double,3> components() const { return {x,y,z}; }
  [[nodiscard]] double component(int axis) const { return axis==0?x:(axis==1?y:z); }
  // Vec3::relative(direction,distance) using a 3-component normal.
  [[nodiscard]] Vec3 relative(std::array<int,3> normal, double distance) const { return {x + distance*normal[0], y + distance*normal[1], z + distance*normal[2]}; }
  [[nodiscard]] Vec3 floor() const { return {std::floor(x), std::floor(y), std::floor(z)}; }
  static constexpr Vec3 zero() { return {0,0,0}; }
  // Vanilla lerp(amount,a,b) free form.
  [[nodiscard]] static Vec3 lerp(double amount, const Vec3& a, const Vec3& b) { return {a.x + amount*(b.x-a.x), a.y + amount*(b.y-a.y), a.z + amount*(b.z-a.z)}; }
  [[nodiscard]] static constexpr Vec3 from_block(std::int32_t bx, std::int32_t by, std::int32_t bz) {
    return {static_cast<double>(bx), static_cast<double>(by), static_cast<double>(bz)};
  }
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

  // horizon-core Aabb parity (subset).
  [[nodiscard]] Vec3 min_position() const { return {min_x, min_y, min_z}; }
  [[nodiscard]] Vec3 max_position() const { return {max_x, max_y, max_z}; }
  [[nodiscard]] Vec3 size() const { return {max_x - min_x, max_y - min_y, max_z - min_z}; }
  [[nodiscard]] double average_size() const { return (max_x-min_x + max_y-min_y + max_z-min_z) / 3.0; }
  [[nodiscard]] Vec3 center() const { return min_position().lerp(max_position(), 0.5); }
  [[nodiscard]] Vec3 bottom_center() const { auto c=center(); return {c.x, min_y, c.z}; }
  [[nodiscard]] AABB move_by(const Vec3& o) const { return {min_x+o.x, min_y+o.y, min_z+o.z, max_x+o.x, max_y+o.y, max_z+o.z}; }
  [[nodiscard]] AABB inflate(const Vec3& a) const { return {min_x-a.x, min_y-a.y, min_z-a.z, max_x+a.x, max_y+a.y, max_z+a.z}; }
  [[nodiscard]] AABB deflate(const Vec3& a) const { return inflate(-a); }
  [[nodiscard]] bool intersects_corners(const Vec3& min, const Vec3& max) const {
    return min_x < max.x && max_x > min.x && min_y < max.y && max_y > min.y && min_z < max.z && max_z > min.z;
  }
  [[nodiscard]] bool contains(const Vec3& p) const { return p.x >= min_x && p.x < max_x && p.y >= min_y && p.y < max_y && p.z >= min_z && p.z < max_z; }

  // Vanilla Aabb.clip: first box face hit by start -> end, with collision epsilon.
  [[nodiscard]] std::optional<Vec3> clip(const Vec3& start, const Vec3& end) const {
    const Vec3 delta = end - start;
    const double origins[3] = {start.x, start.y, start.z};
    const double steps[3] = {delta.x, delta.y, delta.z};
    const double lower[3] = {min_x, min_y, min_z};
    const double upper[3] = {max_x, max_y, max_z};
    double best = 1.0;
    bool hit = false;
    for (int i = 0; i < 3; ++i) {
      const int j = (i + 1) % 3;
      const int k = (i + 2) % 3;
      double plane = 0.0;
      if (steps[i] > kCollisionEpsilon) plane = lower[i];
      else if (steps[i] < -kCollisionEpsilon) plane = upper[i];
      else continue;
      const double t = (plane - origins[i]) / steps[i];
      const double u = origins[j] + t * steps[j];
      const double v = origins[k] + t * steps[k];
      if (0.0 < t && t < best && lower[j] - kCollisionEpsilon < u && u < upper[j] + kCollisionEpsilon &&
          lower[k] - kCollisionEpsilon < v && v < upper[k] + kCollisionEpsilon) {
        best = t;
        hit = true;
      }
    }
    if (!hit) return std::nullopt;
    return start + delta * best;
  }

  [[nodiscard]] bool has_nan() const { return std::isnan(min_x) || std::isnan(min_y) || std::isnan(min_z) || std::isnan(max_x) || std::isnan(max_y) || std::isnan(max_z); }
  // expand_towards/contract
  [[nodiscard]] AABB expand_towards(const Vec3& amount) const {
    double mn[3]={min_x,min_y,min_z}, mx[3]={max_x,max_y,max_z};
    const double v[3]={amount.x,amount.y,amount.z};
    for(int i=0;i<3;++i){ if(v[i]<0.0) mn[i]+=v[i]; else if(v[i]>0.0) mx[i]+=v[i]; }
    return {mn[0],mn[1],mn[2],mx[0],mx[1],mx[2]};
  }
  [[nodiscard]] AABB contract(const Vec3& amount) const {
    double mn[3]={min_x,min_y,min_z}, mx[3]={max_x,max_y,max_z};
    const double v[3]={amount.x,amount.y,amount.z};
    for(int i=0;i<3;++i){ if(v[i]<0.0) mn[i]-=v[i]; else if(v[i]>0.0) mx[i]-=v[i]; }
    return {mn[0],mn[1],mn[2],mx[0],mx[1],mx[2]};
  }
  [[nodiscard]] AABB intersect(const AABB& o) const {
    return {std::max(min_x,o.min_x), std::max(min_y,o.min_y), std::max(min_z,o.min_z), std::min(max_x,o.max_x), std::min(max_y,o.max_y), std::min(max_z,o.max_z)};
  }
  [[nodiscard]] AABB union_bounds(const AABB& o) const {
    return {std::min(min_x,o.min_x), std::min(min_y,o.min_y), std::min(min_z,o.min_z), std::max(max_x,o.max_x), std::max(max_y,o.max_y), std::max(max_z,o.max_z)};
  }
  [[nodiscard]] double distance_squared_to_point(const Vec3& p) const {
    const double dx = std::max(std::max(min_x - p.x, p.x - max_x), 0.0);
    const double dy = std::max(std::max(min_y - p.y, p.y - max_y), 0.0);
    const double dz = std::max(std::max(min_z - p.z, p.z - max_z), 0.0);
    return dx*dx + dy*dy + dz*dz;
  }
  [[nodiscard]] double distance_squared_to_box(const AABB& o) const {
    const double dx = std::max(std::max(min_x - o.max_x, o.min_x - max_x), 0.0);
    const double dy = std::max(std::max(min_y - o.max_y, o.min_y - max_y), 0.0);
    const double dz = std::max(std::max(min_z - o.max_z, o.min_z - max_z), 0.0);
    return dx*dx + dy*dy + dz*dz;
  }
  // with_min/with_max axis
  [[nodiscard]] AABB with_min(int axis, double value) const { double mn[3]={min_x,min_y,min_z}; mn[axis]=value; return {mn[0],mn[1],mn[2],max_x,max_y,max_z}; }
  [[nodiscard]] AABB with_max(int axis, double value) const { double mx[3]={max_x,max_y,max_z}; mx[axis]=value; return {min_x,min_y,min_z,mx[0],mx[1],mx[2]}; }
  [[nodiscard]] double min(int axis) const { return axis==0?min_x:(axis==1?min_y:min_z); }
  [[nodiscard]] double max(int axis) const { return axis==0?max_x:(axis==1?max_y:max_z); }
  // inflate scalar
  [[nodiscard]] AABB inflate(double amount) const { return inflate(Vec3{amount,amount,amount}); }
  [[nodiscard]] AABB move_by(double dx, double dy, double dz) const { return offset(dx,dy,dz); }
  // unit block at integer block pos
  static AABB block(int bx, int by, int bz) { return {(double)bx,(double)by,(double)bz,(double)bx+1.0,(double)by+1.0,(double)bz+1.0}; }
  // Simplified of_size/unit_cube constructors.
  static AABB of_size(const Vec3& center, const Vec3& size) { return {center.x - size.x/2.0, center.y - size.y/2.0, center.z - size.z/2.0, center.x + size.x/2.0, center.y + size.y/2.0, center.z + size.z/2.0}; }
  static AABB unit_cube(const Vec3& lower) { return {lower.x, lower.y, lower.z, lower.x+1.0, lower.y+1.0, lower.z+1.0}; }
};

} // namespace facile::core
