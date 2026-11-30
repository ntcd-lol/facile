#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

#include "facile/core/block_box_iter.hpp"
#include "facile/core/fast_hash.hpp"
#include "facile/core/jmath.hpp"
#include "facile/core/traversal.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

// Rust Result<bool, TraversalError> shape: value=false means the visitor stopped early.
struct SweepResult {
  std::optional<bool> value;
  std::optional<TraversalError> error;

  [[nodiscard]] bool ok() const { return value.has_value(); }
  [[nodiscard]] bool completed() const { return value.has_value() && *value; }
  [[nodiscard]] bool stopped() const { return value.has_value() && !*value; }
};

namespace detail {

[[nodiscard]] inline SweepResult sweep_error(TraversalError error) {
  SweepResult result;
  result.error = error;
  return result;
}

[[nodiscard]] inline double sweep_clamp(double value, double low, double high) {
  if (value < low) return low;
  return java_min(value, high);
}

[[nodiscard]] inline std::array<std::int32_t, 3> furthest_corner(const Vec3& movement) {
  const std::array<double, 3> absolute = {
      std::abs(Vec3{1.0, 0.0, 0.0}.dot(movement)),
      std::abs(Vec3{0.0, 1.0, 0.0}.dot(movement)),
      std::abs(Vec3{0.0, 0.0, 1.0}.dot(movement)),
  };
  const std::array<std::int32_t, 3> sign = {
      movement.x >= 0.0 ? 1 : -1,
      movement.y >= 0.0 ? 1 : -1,
      movement.z >= 0.0 ? 1 : -1,
  };
  if (absolute[0] <= absolute[1] && absolute[0] <= absolute[2]) return {-sign[0], -sign[2], sign[1]};
  if (absolute[1] <= absolute[2]) return {sign[2], -sign[1], -sign[0]};
  return {-sign[1], sign[0], -sign[2]};
}

template <class Visitor>
struct SweepState {
  explicit SweepState(Visitor& v, std::size_t limit) : visitor(v), limit(limit) { visited.reserve(32); }

  bool spend() {
    if (work == limit) {
      error = TraversalError::VisitLimit;
      return false;
    }
    ++work;
    return true;
  }

  bool visit(BlockBoxIter positions, std::int32_t step, bool deduplicate) {
    while (positions.has_next()) {
      const BlockPos pos = positions.next();
      if (!spend()) return false;
      if (deduplicate && !visited.insert(pos.pack()).second) continue;
      if (!visitor(pos, step)) return false;
      if (!deduplicate) visited.insert(pos.pack());
    }
    return true;
  }

  Visitor& visitor;
  FxHashSet<std::int64_t> visited;
  std::size_t work = 0;
  std::size_t limit = 0;
  std::optional<TraversalError> error;
};

template <class State>
bool visit_or_stop(State& state, BlockBoxIter positions, std::int32_t step, bool deduplicate, SweepResult& out) {
  if (state.visit(positions, step, deduplicate)) return true;
  if (state.error) out.error = state.error;
  else out.value = false;
  return false;
}

} // namespace detail

/// Visit blocks and step indices for a moving box, stopping if the callback returns false.
/// Ported from horizon-core geometry::sweep_intersected_blocks.
template <class Visitor>
SweepResult sweep_intersected_blocks(const Vec3& start, const Vec3& end, const AABB& final_box,
                                     std::size_t max_work, Visitor&& visitor) {
  using detail::sweep_error;

  if (!start.is_finite() || !end.is_finite() || !final_box.min_position().is_finite() ||
      !final_box.max_position().is_finite()) {
    return sweep_error(TraversalError::NonFinite);
  }

  const Vec3 movement = end - start;
  if (!movement.is_finite()) return sweep_error(TraversalError::NonFinite);

  constexpr double kTinyEpsilon = 1.0e-5;
  if (movement.length_squared() < kTinyEpsilon * kTinyEpsilon) {
    BlockBoxIter blocks;
    try {
      blocks = between_closed_box(final_box);
    } catch (const BlockIterationTooLarge&) {
      return sweep_error(TraversalError::InvalidBounds);
    }
    std::size_t work = 0;
    while (blocks.has_next()) {
      if (work == max_work) return sweep_error(TraversalError::VisitLimit);
      ++work;
      if (!visitor(blocks.next(), 0)) {
        SweepResult stopped;
        stopped.value = false;
        return stopped;
      }
    }
    SweepResult done;
    done.value = true;
    return done;
  }

  using VisitorType = std::decay_t<Visitor>;
  detail::SweepState<VisitorType> state(visitor, max_work);
  SweepResult result;

  const AABB initial_box = final_box.move_by(movement.scale(-1.0));
  if (!initial_box.min_position().is_finite() || !initial_box.max_position().is_finite()) {
    return sweep_error(TraversalError::NonFinite);
  }
  BlockBoxIter initial;
  try {
    initial = between_box_corners_in_direction(initial_box, movement);
  } catch (const BlockIterationTooLarge&) {
    return sweep_error(TraversalError::InvalidBounds);
  }
  if (!detail::visit_or_stop(state, initial, 0, false, result)) return result;

  const auto size = final_box.size().components();
  const auto corner = detail::furthest_corner(movement);
  const auto center = final_box.center().components();
  const Vec3 finish{center[0] + size[0] * 0.5 * static_cast<double>(corner[0]),
                    center[1] + size[1] * 0.5 * static_cast<double>(corner[1]),
                    center[2] + size[2] * 0.5 * static_cast<double>(corner[2])};
  const Vec3 origin = finish - movement;
  if (!origin.is_finite() || !finish.is_finite() ||
      std::any_of(size.begin(), size.end(), [](double value) { return !std::isfinite(value); })) {
    return sweep_error(TraversalError::NonFinite);
  }

  std::array<std::int32_t, 3> position;
  const auto origin_components = origin.components();
  for (int i = 0; i < 3; ++i) position[i] = jmath::floor_i32(origin_components[i]);

  const auto delta = movement.components();
  std::array<std::int32_t, 3> sign{};
  for (int i = 0; i < 3; ++i) sign[i] = delta[i] == 0.0 ? 0 : (delta[i] > 0.0 ? 1 : -1);

  std::array<double, 3> increment{};
  for (int i = 0; i < 3; ++i) increment[i] = sign[i] == 0 ? std::numeric_limits<double>::max()
                                                          : static_cast<double>(sign[i]) / delta[i];

  std::array<double, 3> boundary{};
  for (int i = 0; i < 3; ++i) {
    const double value = origin_components[i];
    const double fraction = value - std::floor(value);
    boundary[i] = increment[i] * (sign[i] > 0 ? 1.0 - fraction : fraction);
  }

  std::int32_t step = 0;
  while (boundary[0] <= 1.0 || boundary[1] <= 1.0 || boundary[2] <= 1.0) {
    if (!state.spend()) return sweep_error(*state.error);
    int axis;
    if (boundary[0] < boundary[1]) axis = boundary[0] < boundary[2] ? 0 : 2;
    else axis = boundary[1] < boundary[2] ? 1 : 2;

    position[axis] = static_cast<std::int32_t>(static_cast<std::uint32_t>(position[axis]) +
                                               static_cast<std::uint32_t>(sign[axis]));
    boundary[axis] += increment[axis];

    const BlockPos pos{position[0], position[1], position[2]};
    const AABB block_box = AABB::block(pos.x, pos.y, pos.z);
    const auto point = block_box.clip(origin, finish);
    if (!point) continue;

    step = static_cast<std::int32_t>(static_cast<std::uint32_t>(step) + 1u);
    const auto point_components = point->components();
    std::array<double, 3> clamped{};
    for (int i = 0; i < 3; ++i) {
      clamped[i] = detail::sweep_clamp(point_components[i], static_cast<double>(position[i]) + kTinyEpsilon,
                                       static_cast<double>(position[i]) + 1.0 - kTinyEpsilon);
    }
    std::array<std::int32_t, 3> opposite{};
    for (int i = 0; i < 3; ++i) {
      opposite[i] = jmath::floor_i32(clamped[i] - size[i] * static_cast<double>(corner[i]));
    }

    BlockBoxIter blocks;
    try {
      blocks = BlockBoxIter::between_corners_in_direction(pos, BlockPos{opposite[0], opposite[1], opposite[2]}, movement);
    } catch (const BlockIterationTooLarge&) {
      return sweep_error(TraversalError::InvalidBounds);
    }
    if (!detail::visit_or_stop(state, blocks, step, true, result)) return result;
  }

  BlockBoxIter final_blocks;
  try {
    final_blocks = between_box_corners_in_direction(final_box, movement);
  } catch (const BlockIterationTooLarge&) {
    return sweep_error(TraversalError::InvalidBounds);
  }
  const std::int32_t final_step = static_cast<std::int32_t>(static_cast<std::uint32_t>(step) + 1u);
  if (!detail::visit_or_stop(state, final_blocks, final_step, true, result)) return result;

  result.value = true;
  return result;
}

} // namespace facile::core
