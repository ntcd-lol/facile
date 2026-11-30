#pragma once

// Port of crates/horizon-core/src/geometry/border.rs: pinned world-border
// extent geometry and tick-driven size interpolation only. Saved-data codecs,
// listeners, damage and synchronization remain separate layers.

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

#include "facile/core/shape.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

enum class BorderStatus { Stationary, Growing, Shrinking };

namespace detail_geometry_border {

// Bit-preserving Java min/max: the shared vec3.hpp helpers canonicalize NaNs,
// while horizon-core propagates the original NaN and -0.0 bits.
[[nodiscard]] inline double java_min(double a, double b) {
  if (std::isnan(a)) return a;
  if (std::isnan(b)) return b;
  if (a == 0.0 && b == 0.0) {
    return std::bit_cast<double>(std::bit_cast<std::uint64_t>(a) | std::bit_cast<std::uint64_t>(b));
  }
  return a <= b ? a : b;
}

[[nodiscard]] inline double java_max(double a, double b) {
  if (std::isnan(a)) return a;
  if (std::isnan(b)) return b;
  if (a == 0.0 && b == 0.0) {
    return std::bit_cast<double>(std::bit_cast<std::uint64_t>(a) & std::bit_cast<std::uint64_t>(b));
  }
  return a >= b ? a : b;
}

[[nodiscard]] inline double clamp(double value, double low, double high) {
  if (value < low) return low;
  return java_min(value, high);
}

}  // namespace detail_geometry_border

struct BorderError {
  enum class Kind { InvalidParameters, Shape };

  Kind kind = Kind::InvalidParameters;
  ShapeError shape_error = ShapeError::InvalidBounds;

  [[nodiscard]] static BorderError invalid_parameters() {
    return BorderError{Kind::InvalidParameters, ShapeError::InvalidBounds};
  }
  [[nodiscard]] static BorderError from_shape(ShapeError error) {
    return BorderError{Kind::Shape, error};
  }
  [[nodiscard]] const char* message() const noexcept {
    if (kind == Kind::InvalidParameters) {
      return "border requires finite nonnegative sizes, finite centers and nonnegative limits/duration";
    }
    return "invalid voxel shape";
  }
};

struct BorderUnitResult {
  std::optional<BorderError> error;

  [[nodiscard]] static BorderUnitResult ok() { return BorderUnitResult{}; }
  [[nodiscard]] static BorderUnitResult failure(BorderError value) { return BorderUnitResult{value}; }
  [[nodiscard]] bool is_ok() const noexcept { return !error.has_value(); }
  [[nodiscard]] bool is_err() const noexcept { return error.has_value(); }
};

class BorderGeometry;

struct BorderGeometryResult {
  std::shared_ptr<BorderGeometry> value;
  std::optional<BorderError> error;

  [[nodiscard]] static BorderGeometryResult success(BorderGeometry value_);
  [[nodiscard]] static BorderGeometryResult failure(BorderError error_);
  [[nodiscard]] bool is_ok() const noexcept { return value != nullptr; }
  [[nodiscard]] bool is_err() const noexcept { return error.has_value(); }
  [[nodiscard]] BorderGeometry& operator*();
  [[nodiscard]] const BorderGeometry& operator*() const;
  [[nodiscard]] BorderGeometry* operator->() { return value.get(); }
  [[nodiscard]] const BorderGeometry* operator->() const { return value.get(); }
};

class BorderGeometry {
 public:
  using Bounds = std::array<double, 4>;
  using Center = std::array<double, 2>;

  // Rust: BorderGeometry::new.
  [[nodiscard]] static BorderGeometryResult create(Center center, double size, std::int32_t absolute_max);

  [[nodiscard]] Center center() const noexcept { return center_; }
  [[nodiscard]] std::int32_t absolute_max() const noexcept { return absolute_max_; }

  [[nodiscard]] BorderUnitResult set_center(Center center);
  [[nodiscard]] BorderUnitResult set_absolute_max(std::int32_t limit);
  [[nodiscard]] BorderUnitResult set_size(double size);
  [[nodiscard]] BorderUnitResult lerp_size_between(double from, double to, std::int64_t duration);
  [[nodiscard]] BorderUnitResult tick();

  [[nodiscard]] double size() const noexcept;
  [[nodiscard]] double lerp_target() const noexcept;
  [[nodiscard]] std::int64_t lerp_time() const noexcept;
  [[nodiscard]] double lerp_speed() const noexcept;
  [[nodiscard]] BorderStatus status() const noexcept;

  /// [minX, minZ, maxX, maxZ]. Ordinary collision bounds use partial_tick=0,
  /// hence the previous size while moving. Static extents ignore partial_tick.
  [[nodiscard]] Bounds bounds(float partial_tick) const;
  [[nodiscard]] ShapeResult<VoxelShape> collision_shape() const;
  [[nodiscard]] double distance_to_border(double x, double z) const;
  [[nodiscard]] bool is_within_bounds(double x, double z, double margin) const;
  [[nodiscard]] bool is_inside_close_to_border(double entity_x, double entity_z, const AABB& entity_bounds) const;

 private:
  struct StaticExtent {
    double size = 0.0;
    Bounds bounds{};
    VoxelShape shape;
  };
  struct MovingExtent {
    double from = 0.0;
    double to = 0.0;
    std::int64_t duration = 0;
    std::int64_t remaining = 0;
    double size = 0.0;
    double previous = 0.0;
  };
  using Extent = std::variant<StaticExtent, MovingExtent>;

  [[nodiscard]] static std::optional<BorderError> stationary(Center center, double size, std::int32_t absolute_max,
                                                              Extent& out);
  [[nodiscard]] static Bounds extent_bounds(Center center, double size, std::int32_t absolute_max);
  [[nodiscard]] static ShapeResult<VoxelShape> shape_for(const Bounds& bounds);
  [[nodiscard]] static double moving_size(double from, double to, std::int64_t duration, std::int64_t remaining);

  Center center_{0.0, 0.0};
  std::int32_t absolute_max_ = 0;
  Extent extent_{StaticExtent{}};
};

inline BorderGeometryResult BorderGeometryResult::success(BorderGeometry value_) {
  BorderGeometryResult result;
  result.value = std::make_shared<BorderGeometry>(std::move(value_));
  return result;
}

inline BorderGeometryResult BorderGeometryResult::failure(BorderError error_) {
  BorderGeometryResult result;
  result.error = error_;
  return result;
}

inline BorderGeometry& BorderGeometryResult::operator*() { return *value; }
inline const BorderGeometry& BorderGeometryResult::operator*() const { return *value; }

inline BorderGeometryResult BorderGeometry::create(Center center, double size, std::int32_t absolute_max) {
  if (!std::isfinite(center[0]) || !std::isfinite(center[1]) || !std::isfinite(size) || size < 0.0 ||
      absolute_max < 0) {
    return BorderGeometryResult::failure(BorderError::invalid_parameters());
  }
  BorderGeometry geometry;
  geometry.center_ = center;
  geometry.absolute_max_ = absolute_max;
  if (auto error = stationary(center, size, absolute_max, geometry.extent_)) {
    return BorderGeometryResult::failure(*error);
  }
  return BorderGeometryResult::success(std::move(geometry));
}

inline std::optional<BorderError> BorderGeometry::stationary(Center center, double size, std::int32_t absolute_max,
                                                              Extent& out) {
  const Bounds box = extent_bounds(center, size, absolute_max);
  auto shape = shape_for(box);
  if (shape.is_err()) return BorderError::from_shape(*shape.error);
  out = StaticExtent{size, box, *shape.value};
  return std::nullopt;
}

inline BorderGeometry::Bounds BorderGeometry::extent_bounds(Center center, double size, std::int32_t absolute_max) {
  const double limit = static_cast<double>(absolute_max);
  // Rust converts -absolute_max in i32 before casting to f64 (so 0 stays +0.0).
  const double lower = static_cast<double>(static_cast<std::int32_t>(-absolute_max));
  return {detail_geometry_border::clamp(center[0] - size / 2.0, lower, limit),
          detail_geometry_border::clamp(center[1] - size / 2.0, lower, limit),
          detail_geometry_border::clamp(center[0] + size / 2.0, lower, limit),
          detail_geometry_border::clamp(center[1] + size / 2.0, lower, limit)};
}

inline ShapeResult<VoxelShape> BorderGeometry::shape_for(const Bounds& bounds) {
  const double infinity = std::numeric_limits<double>::infinity();
  auto all = VoxelShape::from_box(AABB{-infinity, -infinity, -infinity, infinity, infinity, infinity});
  if (all.is_err()) return all;
  auto inside = VoxelShape::from_box(AABB{std::floor(bounds[0]), -infinity, std::floor(bounds[1]),
                                          std::ceil(bounds[2]), infinity, std::ceil(bounds[3])});
  if (inside.is_err()) return inside;
  return all->join(*inside, ShapeOp::kOnlyFirst());
}

inline double BorderGeometry::moving_size(double from, double to, std::int64_t duration, std::int64_t remaining) {
  const double fraction = (static_cast<double>(duration) - static_cast<double>(remaining)) /
                          static_cast<double>(duration);
  // For duration == 0 the fraction is NaN (or +inf after a tick); like Rust,
  // the `< 1.0` test is then false and the target size is returned.
  if (fraction < 1.0) return from + fraction * (to - from);
  return to;
}

inline BorderUnitResult BorderGeometry::set_center(Center center) {
  if (!std::isfinite(center[0]) || !std::isfinite(center[1])) {
    return BorderUnitResult::failure(BorderError::invalid_parameters());
  }
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    Extent next;
    if (auto error = stationary(center, current->size, absolute_max_, next)) {
      return BorderUnitResult::failure(*error);
    }
    extent_ = std::move(next);
  }
  center_ = center;
  return BorderUnitResult::ok();
}

inline BorderUnitResult BorderGeometry::set_absolute_max(std::int32_t limit) {
  if (limit < 0) return BorderUnitResult::failure(BorderError::invalid_parameters());
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    Extent next;
    if (auto error = stationary(center_, current->size, limit, next)) {
      return BorderUnitResult::failure(*error);
    }
    extent_ = std::move(next);
  }
  absolute_max_ = limit;
  return BorderUnitResult::ok();
}

inline BorderUnitResult BorderGeometry::set_size(double size) {
  if (!std::isfinite(size) || size < 0.0) return BorderUnitResult::failure(BorderError::invalid_parameters());
  Extent next;
  if (auto error = stationary(center_, size, absolute_max_, next)) {
    return BorderUnitResult::failure(*error);
  }
  extent_ = std::move(next);
  return BorderUnitResult::ok();
}

inline BorderUnitResult BorderGeometry::lerp_size_between(double from, double to, std::int64_t duration) {
  if (!std::isfinite(from) || !std::isfinite(to) || from < 0.0 || to < 0.0 || duration < 0) {
    return BorderUnitResult::failure(BorderError::invalid_parameters());
  }
  if (from == to) return set_size(to);
  const double size = moving_size(from, to, duration, duration);
  extent_ = MovingExtent{from, to, duration, duration, size, size};
  return BorderUnitResult::ok();
}

inline BorderUnitResult BorderGeometry::tick() {
  if (auto* moving = std::get_if<MovingExtent>(&extent_)) {
    // i64::wrapping_sub(1), without signed overflow.
    moving->remaining = std::bit_cast<std::int64_t>(std::bit_cast<std::uint64_t>(moving->remaining) - 1U);
    moving->previous = moving->size;
    moving->size = moving_size(moving->from, moving->to, moving->duration, moving->remaining);
    if (moving->remaining <= 0) {
      Extent next;
      if (auto error = stationary(center_, moving->to, absolute_max_, next)) {
        return BorderUnitResult::failure(*error);
      }
      extent_ = std::move(next);
    }
  }
  return BorderUnitResult::ok();
}

inline double BorderGeometry::size() const noexcept {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) return current->size;
  return std::get<MovingExtent>(extent_).size;
}

inline double BorderGeometry::lerp_target() const noexcept {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) return current->size;
  return std::get<MovingExtent>(extent_).to;
}

inline std::int64_t BorderGeometry::lerp_time() const noexcept {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    static_cast<void>(current);
    return 0;
  }
  return std::get<MovingExtent>(extent_).remaining;
}

inline double BorderGeometry::lerp_speed() const noexcept {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    static_cast<void>(current);
    return 0.0;
  }
  const auto& moving = std::get<MovingExtent>(extent_);
  return std::abs(moving.from - moving.to) / static_cast<double>(moving.duration);
}

inline BorderStatus BorderGeometry::status() const noexcept {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    static_cast<void>(current);
    return BorderStatus::Stationary;
  }
  const auto& moving = std::get<MovingExtent>(extent_);
  return moving.to < moving.from ? BorderStatus::Shrinking : BorderStatus::Growing;
}

inline BorderGeometry::Bounds BorderGeometry::bounds(float partial_tick) const {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) return current->bounds;
  const auto& moving = std::get<MovingExtent>(extent_);
  const double interpolated = moving.previous + static_cast<double>(partial_tick) * (moving.size - moving.previous);
  return extent_bounds(center_, interpolated, absolute_max_);
}

inline ShapeResult<VoxelShape> BorderGeometry::collision_shape() const {
  if (const auto* current = std::get_if<StaticExtent>(&extent_)) {
    return ShapeResult<VoxelShape>::success(current->shape);
  }
  return shape_for(bounds(0.0F));
}

inline double BorderGeometry::distance_to_border(double x, double z) const {
  const auto [min_x, min_z, max_x, max_z] = bounds(0.0F);
  return detail_geometry_border::java_min(
      detail_geometry_border::java_min(detail_geometry_border::java_min(x - min_x, max_x - x), z - min_z),
      max_z - z);
}

inline bool BorderGeometry::is_within_bounds(double x, double z, double margin) const {
  const auto [min_x, min_z, max_x, max_z] = bounds(0.0F);
  return x >= min_x - margin && x < max_x + margin && z >= min_z - margin && z < max_z + margin;
}

inline bool BorderGeometry::is_inside_close_to_border(double entity_x, double entity_z,
                                                       const AABB& entity_bounds) const {
  const Vec3 extent = entity_bounds.size();
  const double margin = detail_geometry_border::java_max(
      detail_geometry_border::java_max(std::abs(extent.x), std::abs(extent.z)), 1.0);
  return distance_to_border(entity_x, entity_z) < margin * 2.0 &&
         is_within_bounds(entity_x, entity_z, margin);
}

}  // namespace facile::core
