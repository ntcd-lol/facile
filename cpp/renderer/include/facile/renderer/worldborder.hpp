#pragma once

// Port of crates/horizon-client-render/src/worldborder.rs: the world border
// extent geometry (static or moving, with the previous size for partial ticks)
// plus damage and warning settings, and how strongly the warning vignette shows.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "facile/core/geometry_border.hpp"
#include "facile/core/nbt.hpp"

namespace facile::renderer {

using facile::core::BorderError;
using facile::core::BorderGeometry;
using facile::core::BorderStatus;

// WorldBorder.MAX_SIZE (the float 5.999997E7 as a double).
inline constexpr double kMaxBorderSize = 59'999'968.0;

// BorderStatus.getColor: the wall colour.
[[nodiscard]] inline std::uint32_t status_color(BorderStatus status) {
  switch (status) {
    case BorderStatus::Growing:
      return 0x40FF80u;
    case BorderStatus::Shrinking:
      return 0xFF3030u;
    case BorderStatus::Stationary:
      return 0x20A0FFu;
  }
  return 0x20A0FFu;
}

// Math.min(double, double), including the signed-zero rule.
[[nodiscard]] inline double jmin(double a, double b) {
  if (std::isnan(a)) return a;
  if (a == 0.0 && b == 0.0 && std::signbit(b)) return b;
  return a <= b ? a : b;
}
// Math.max(double, double), including the signed-zero rule.
[[nodiscard]] inline double jmax(double a, double b) {
  if (std::isnan(a)) return a;
  if (a == 0.0 && b == 0.0 && std::signbit(a)) return b;
  return a >= b ? a : b;
}
// Mth.clamp(double, double, double).
[[nodiscard]] inline double jclamp(double v, double lo, double hi) {
  if (v < lo) return lo;
  return jmin(v, hi);
}

// The border warning strength of `Hud.extractVignette` for a camera
// `distance` from a border with `warning_blocks`, `warning_time`, its
// `lerp_speed` and how far its size still has to move.
[[nodiscard]] inline float border_warning(float distance, std::int32_t warning_blocks, std::int32_t warning_time,
                                         double lerp_speed, double size_left) {
  const double moving = jmin(lerp_speed * static_cast<double>(warning_time), std::abs(size_left));
  const double warning_distance = jmax(static_cast<double>(warning_blocks), moving);
  if (static_cast<double>(distance) < warning_distance) {
    return 1.0F - static_cast<float>(static_cast<double>(distance) / warning_distance);
  }
  return 0.0F;
}

class WorldBorder {
 public:
  WorldBorder() : WorldBorder(default_border()) {}

  // Its extent, for collisions.
  [[nodiscard]] const BorderGeometry& geometry() const noexcept { return geometry_; }
  [[nodiscard]] BorderGeometry& geometry() noexcept { return geometry_; }

  [[nodiscard]] std::array<double, 2> center() const noexcept { return geometry_.center(); }

  // setCenter (non-finite centres are ignored).
  void set_center(std::array<double, 2> center) { (void)geometry_.set_center(center); }

  [[nodiscard]] std::int32_t absolute_max_size() const noexcept { return geometry_.absolute_max(); }

  // setAbsoluteMaxSize.
  void set_absolute_max_size(std::int32_t limit) { (void)geometry_.set_absolute_max(limit); }

  // getSize.
  [[nodiscard]] double size() const noexcept { return geometry_.size(); }

  // getLerpTarget.
  [[nodiscard]] double target_size() const noexcept { return geometry_.lerp_target(); }

  // getLerpTime: ticks left in a size change (0 when none).
  [[nodiscard]] std::int64_t remaining_ticks() const noexcept { return geometry_.lerp_time(); }

  // getLerpSpeed: blocks per tick.
  [[nodiscard]] double lerp_speed() const noexcept { return geometry_.lerp_speed(); }

  // getStatus.
  [[nodiscard]] BorderStatus status() const noexcept { return geometry_.status(); }

  void set_size(double size) { (void)geometry_.set_size(std::clamp(size, 1.0, kMaxBorderSize)); }

  // lerpSizeBetween(from, to, ticks) (what the server and the border packets do).
  void lerp_between(double from, double to, std::int64_t ticks) {
    (void)geometry_.lerp_size_between(from, to, ticks);
  }

  // A size change from the current size (/worldborder set|add with a time).
  void lerp_to(double to, std::int64_t ticks) {
    if (ticks <= 0) {
      set_size(to);
    } else {
      lerp_between(size(), std::clamp(to, 1.0, kMaxBorderSize), ticks);
    }
  }

  // tick.
  void tick() { (void)geometry_.tick(); }

  // getMinX(partial), getMinZ, getMaxX, getMaxZ.
  [[nodiscard]] std::array<double, 4> bounds_at(float partial) const { return geometry_.bounds(partial); }

  // getMinX() etc. (partial tick 0: the previous size while moving).
  [[nodiscard]] std::array<double, 4> bounds() const { return bounds_at(0.0F); }

  // getDistanceToBorder(x, z): negative outside.
  [[nodiscard]] double distance(double x, double z) const { return geometry_.distance_to_border(x, z); }

  [[nodiscard]] bool contains(double x, double z) const { return geometry_.is_within_bounds(x, z, 0.0); }

  // Hud.extractVignette: how strongly the vignette turns red at (x, z), 0 when
  // outside the warning distance.
  [[nodiscard]] float warning_strength(double x, double z) const {
    return border_warning(static_cast<float>(distance(x, z)), warning_distance, warning_time, lerp_speed(),
                          target_size() - size());
  }

  // Clamp a point so a body of half-width `half` stays inside.
  [[nodiscard]] std::array<double, 2> clamp_point(double x, double z, double half) const {
    const auto [min_x, min_z, max_x, max_z] = bounds();
    return {std::clamp(x, min_x + half, std::max(max_x - half, min_x + half)),
            std::clamp(z, min_z + half, std::max(max_z - half, min_z + half))};
  }

  [[nodiscard]] facile::core::nbt::Tag pack() const {
    using facile::core::nbt::Tag;
    facile::core::nbt::Compound c;
    c["center_x"] = Tag{center()[0]};
    c["center_z"] = Tag{center()[1]};
    c["size"] = Tag{size()};
    c["damage_per_block"] = Tag{damage_per_block};
    c["safe_zone"] = Tag{safe_zone};
    c["warning_blocks"] = Tag::int_(warning_distance);
    c["warning_time"] = Tag::int_(warning_time);
    c["lerp_target"] = Tag{target_size()};
    c["lerp_time"] = Tag::long_(remaining_ticks());
    return Tag::compound(std::move(c));
  }

  [[nodiscard]] static WorldBorder unpack(const facile::core::nbt::Tag& tag) {
    using facile::core::nbt::Tag;
    using facile::core::nbt::Type;
    auto d = [&](const char* k, double def) -> double {
      const Tag* t = tag.get(k);
      if (t != nullptr && t->type() == Type::Double) return std::get<double>(t->value);
      return def;
    };
    auto i = [&](const char* k, std::int32_t def) -> std::int32_t {
      const Tag* t = tag.get(k);
      if (t != nullptr && t->type() == Type::Int) return std::get<std::int32_t>(t->value);
      return def;
    };
    const double size_value = std::clamp(d("size", kMaxBorderSize), 1.0, kMaxBorderSize);
    WorldBorder b;
    b.damage_per_block = d("damage_per_block", 0.2);
    b.safe_zone = d("safe_zone", 5.0);
    b.warning_distance = i("warning_blocks", 5);
    b.warning_time = i("warning_time", 300);
    b.set_center({d("center_x", 0.0), d("center_z", 0.0)});
    b.set_size(size_value);
    const Tag* lt = tag.get("lerp_time");
    if (lt != nullptr && lt->type() == Type::Long) {
      const std::int64_t t = std::get<std::int64_t>(lt->value);
      if (t > 0) {
        const double to = d("lerp_target", size_value);
        b.lerp_between(size_value, std::clamp(to, 1.0, kMaxBorderSize), t);
      }
    }
    return b;
  }

  [[nodiscard]] bool operator==(const WorldBorder& other) const {
    return center() == other.center() && size() == other.size() && target_size() == other.target_size() &&
           remaining_ticks() == other.remaining_ticks() && absolute_max_size() == other.absolute_max_size() &&
           damage_per_block == other.damage_per_block && safe_zone == other.safe_zone &&
           warning_distance == other.warning_distance && warning_time == other.warning_time;
  }
  [[nodiscard]] bool operator!=(const WorldBorder& other) const { return !(*this == other); }

  double damage_per_block = 0.2;
  double safe_zone = 5.0;
  std::int32_t warning_distance = 5;
  std::int32_t warning_time = 300;

 private:
  explicit WorldBorder(BorderGeometry geometry) : geometry_(std::move(geometry)) {}

  [[nodiscard]] static BorderGeometry default_border() {
    auto created = BorderGeometry::create({0.0, 0.0}, kMaxBorderSize, 29'999'984);
    if (created.is_err() || created.value == nullptr) {
      // Fallback: a minimal valid border if construction unexpectedly fails.
      auto fallback = BorderGeometry::create({0.0, 0.0}, 1.0, 29'999'984);
      return std::move(*fallback.value);
    }
    return std::move(*created.value);
  }

  BorderGeometry geometry_;
};

}  // namespace facile::renderer
