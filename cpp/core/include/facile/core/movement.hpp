#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "facile/core/shape.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

/// The lower block is queried lazily only when the current shape is empty.
template <class Below>
[[nodiscard]] double block_floor_height(const VoxelShape& shape, Below&& below) {
  if (!shape.is_empty()) return shape.max(1);
  const double height = below().max(1);
  return height >= 1.0 ? height - 1.0 : -std::numeric_limits<double>::infinity();
}

[[nodiscard]] inline AABB entity_collision_bounds(const Vec3& movement, const AABB& aabb, float max_step) {
  return aabb.expand_towards(movement).expand_towards(Vec3{0.0, static_cast<double>(max_step), 0.0});
}

/// Resolve vanilla's Y-first, magnitude-dependent horizontal ordering over an
/// already selected collider list.
[[nodiscard]] inline Vec3 resolve_shape_movement(const Vec3& movement, const AABB& aabb,
                                                 std::span<const VoxelShape* const> shapes) {
  if (shapes.empty()) return movement;
  std::array<double, 3> result{0.0, 0.0, 0.0};
  for (const Axis axis : axis_step_order(movement)) {
    const std::size_t i = static_cast<std::size_t>(axis);
    const double amount = movement.components()[i];
    if (amount == 0.0) continue;
    const AABB moved = aabb.move_by(Vec3{result[0], result[1], result[2]});
    result[i] = VoxelShape::collide_all(i, moved,
                                        std::vector<const VoxelShape*>(shapes.begin(), shapes.end()), amount);
  }
  return Vec3{result[0], result[1], result[2]};
}

[[nodiscard]] inline std::vector<const VoxelShape*> shape_ptrs(
    std::initializer_list<const VoxelShape*> shapes) {
  return std::vector<const VoxelShape*>(shapes.begin(), shapes.end());
}

namespace detail_movement {

[[nodiscard]] inline std::uint32_t f32_total_key(float value) {
  const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
  return (bits & 0x80000000u) != 0 ? ~bits : (bits | 0x80000000u);
}

} // namespace detail_movement

/// Candidate heights from Entity.collectCandidateStepUpHeights, including its
/// float narrowing, signed-zero set identity, current-Y exclusion and sorting.
[[nodiscard]] inline std::vector<float> candidate_step_heights(
    const AABB& aabb, std::span<const VoxelShape* const> shapes, float max_step, float current_y) {
  std::vector<float> heights;
  heights.reserve(4);
  for (const VoxelShape* shape : shapes) {
    for (const double coordinate : shape->coordinates(1)) {
      float height = static_cast<float>(coordinate - aabb.min(1));
      if (height < 0.0f || height == current_y) continue;
      if (height > max_step) break;
      if (std::isnan(height)) height = std::numeric_limits<float>::quiet_NaN();
      const std::uint32_t bits = std::bit_cast<std::uint32_t>(height);
      if (std::none_of(heights.begin(), heights.end(), [&](float old) {
            return std::bit_cast<std::uint32_t>(old) == bits;
          })) {
        heights.push_back(height);
      }
    }
  }
  std::sort(heights.begin(), heights.end(), [](float a, float b) {
    return detail_movement::f32_total_key(a) < detail_movement::f32_total_key(b);
  });
  return heights;
}

/// Infallible step resolution. `collect` receives a query AABB and returns the
/// vanilla-equivalent collider list for that query.
template <class Collect>
[[nodiscard]] Vec3 resolve_step_movement(const Vec3& movement, const AABB& aabb, float max_step, bool on_ground,
                                         Collect&& collect) {
  const auto query_shapes = [&](const AABB& bounds) {
    return std::vector<const VoxelShape*>(collect(bounds));
  };

  Vec3 resolved = movement;
  if (movement.length_squared() != 0.0) {
    const auto shapes = query_shapes(aabb.expand_towards(movement));
    resolved = resolve_shape_movement(movement, aabb, shapes);
  }
  const bool landed = movement.y != resolved.y && movement.y < 0.0;
  if (max_step > 0.0f && (landed || on_ground) &&
      (movement.x != resolved.x || movement.z != resolved.z)) {
    const AABB step_box = landed ? aabb.move_by(Vec3{0.0, resolved.y, 0.0}) : aabb;
    AABB query = step_box.expand_towards(Vec3{movement.x, static_cast<double>(max_step), movement.z});
    if (!landed) {
      query = query.expand_towards(Vec3{0.0, -static_cast<double>(1.0e-5f), 0.0});
    }
    const auto shapes = query_shapes(query);
    const auto heights = candidate_step_heights(step_box, shapes, max_step, static_cast<float>(resolved.y));
    for (const float height : heights) {
      const Vec3 candidate = resolve_shape_movement(
          Vec3{movement.x, static_cast<double>(height), movement.z}, step_box, shapes);
      if (candidate.horizontal_distance_squared() > resolved.horizontal_distance_squared()) {
        return candidate - Vec3{0.0, aabb.min(1) - step_box.min(1), 0.0};
      }
    }
  }
  return resolved;
}

template <class E>
struct ShapeCollectionResult {
  std::vector<const VoxelShape*> shapes;
  std::optional<E> error;
  [[nodiscard]] bool ok() const { return !error.has_value(); }
};

template <class E>
struct StepMovementResult {
  std::optional<Vec3> value;
  std::optional<E> error;
  [[nodiscard]] bool ok() const { return value.has_value(); }
};

/// Fallible counterpart of resolve_step_movement. A provider failure stops
/// before the next query and returns no movement result.
template <class E, class Collect>
[[nodiscard]] StepMovementResult<E> try_resolve_step_movement(const Vec3& movement, const AABB& aabb,
                                                              float max_step, bool on_ground, Collect&& collect) {
  Vec3 resolved = movement;
  if (movement.length_squared() != 0.0) {
    auto first = collect(aabb.expand_towards(movement));
    if (!first.ok()) return StepMovementResult<E>{std::nullopt, first.error};
    resolved = resolve_shape_movement(movement, aabb, first.shapes);
  }
  const bool landed = movement.y != resolved.y && movement.y < 0.0;
  if (max_step > 0.0f && (landed || on_ground) &&
      (movement.x != resolved.x || movement.z != resolved.z)) {
    const AABB step_box = landed ? aabb.move_by(Vec3{0.0, resolved.y, 0.0}) : aabb;
    AABB query = step_box.expand_towards(Vec3{movement.x, static_cast<double>(max_step), movement.z});
    if (!landed) query = query.expand_towards(Vec3{0.0, -static_cast<double>(1.0e-5f), 0.0});
    auto second = collect(query);
    if (!second.ok()) return StepMovementResult<E>{std::nullopt, second.error};
    const auto heights = candidate_step_heights(step_box, second.shapes, max_step, static_cast<float>(resolved.y));
    for (const float height : heights) {
      const Vec3 candidate = resolve_shape_movement(
          Vec3{movement.x, static_cast<double>(height), movement.z}, step_box, second.shapes);
      if (candidate.horizontal_distance_squared() > resolved.horizontal_distance_squared()) {
        return StepMovementResult<E>{candidate - Vec3{0.0, aabb.min(1) - step_box.min(1), 0.0}, std::nullopt};
      }
    }
  }
  return StepMovementResult<E>{resolved, std::nullopt};
}

} // namespace facile::core
