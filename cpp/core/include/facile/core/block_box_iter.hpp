#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>

#include "facile/core/position.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

enum class Axis : std::size_t { X = 0, Y = 1, Z = 2 };
inline constexpr std::array<Axis, 3> kAxisAll = {Axis::X, Axis::Y, Axis::Z};

enum class Direction : std::uint8_t { Down = 0, Up = 1, North = 2, South = 3, West = 4, East = 5 };
inline constexpr std::array<Direction, 6> kDirectionAll = {Direction::Down, Direction::Up, Direction::North, Direction::South, Direction::West, Direction::East};

[[nodiscard]] constexpr Direction direction_opposite(Direction d) {
  switch (d) {
  case Direction::Down: return Direction::Up;
  case Direction::Up: return Direction::Down;
  case Direction::North: return Direction::South;
  case Direction::South: return Direction::North;
  case Direction::West: return Direction::East;
  case Direction::East: return Direction::West;
  }
  return Direction::North;
}

[[nodiscard]] constexpr std::array<std::int32_t, 3> direction_normal(Direction d) {
  switch (d) {
  case Direction::Down: return {0, -1, 0};
  case Direction::Up: return {0, 1, 0};
  case Direction::North: return {0, 0, -1};
  case Direction::South: return {0, 0, 1};
  case Direction::West: return {-1, 0, 0};
  case Direction::East: return {1, 0, 0};
  }
  return {0, 0, 0};
}

[[nodiscard]] inline Direction direction_approximate_nearest(const Vec3& vector) {
  const float x = static_cast<float>(vector.x), y = static_cast<float>(vector.y), z = static_cast<float>(vector.z);
  float best = 0x1p-149f; // f32::from_bits(1)
  Direction result = Direction::North;
  for (Direction d : kDirectionAll) {
    auto n = direction_normal(d);
    const float dot = x * n[0] + y * n[1] + z * n[2];
    if (dot > best) { best = dot; result = d; }
  }
  return result;
}

// Java movement order: X vs Z absolute comparison, innermost order reversed by caller.
[[nodiscard]] inline std::array<Axis, 3> axis_step_order(const Vec3& movement) {
  if (std::abs(movement.x) < std::abs(movement.z)) return {Axis::Y, Axis::Z, Axis::X};
  return {Axis::Y, Axis::X, Axis::Z};
}

struct BlockIterationTooLarge : std::runtime_error {
  BlockIterationTooLarge() : std::runtime_error("block box exceeds the positive Java-int iteration domain") {}
};

// Inclusive block boxes in vanilla fixed/movement-dependent visit orders, ported from horizon-core position::BlockBoxIter.
class BlockBoxIter {
public:
  [[nodiscard]] static BlockBoxIter between_closed(BlockPos a, BlockPos b) { return make(a, b, false, Vec3{}); }
  [[nodiscard]] static BlockBoxIter between_corners_in_direction(BlockPos a, BlockPos b, const Vec3& direction) {
    return make(a, b, true, direction);
  }

  [[nodiscard]] bool has_next() const { return index_ < count_; }
  [[nodiscard]] std::size_t remaining() const { return count_ - index_; }
  [[nodiscard]] std::size_t count() const { return count_; }

  BlockPos next() {
    // index is independent of later cursor updates; compute from current index.
    std::size_t index = index_;
    std::array<std::int32_t, 3> point = start_;
    for (Axis axis : axes_) {
      const auto i = static_cast<std::size_t>(axis);
      const auto offset = index % sizes_[i];
      index /= sizes_[i];
      point[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(point[i]) +
                                           static_cast<std::uint32_t>(steps_[i] * static_cast<std::int32_t>(offset)));
    }
    ++index_;
    return BlockPos{point[0], point[1], point[2]};
  }

  // STL-style.
  [[nodiscard]] bool operator!=(std::nullptr_t) const { return has_next(); }
  BlockPos operator*() { return next(); }

private:
  static BlockBoxIter make(BlockPos a, BlockPos b, bool directional, const Vec3& direction) {
    std::array<std::int32_t, 3> pa{a.x, a.y, a.z};
    std::array<std::int32_t, 3> pb{b.x, b.y, b.z};
    std::array<std::int32_t, 3> min{};
    std::array<std::int32_t, 3> max{};
    for (int i = 0; i < 3; ++i) { min[i] = pa[i] < pb[i] ? pa[i] : pb[i]; max[i] = pa[i] > pb[i] ? pa[i] : pb[i]; }
    std::array<std::uint64_t, 3> sizes{};
    std::uint64_t total = 1;
    for (int i = 0; i < 3; ++i) {
      sizes[i] = static_cast<std::uint64_t>(static_cast<std::int64_t>(max[i]) - min[i] + 1);
      total *= sizes[i];
      if (total > 0x7FFFFFFFu) throw BlockIterationTooLarge{};
    }
    BlockBoxIter it;
    it.start_ = min;
    it.steps_ = {1, 1, 1};
    if (directional) {
      for (Axis axis : kAxisAll) {
        const auto i = static_cast<std::size_t>(axis);
        const double comp = i == 0 ? direction.x : (i == 1 ? direction.y : direction.z);
        // NaN takes negative direction in Java dcmpl branch.
        const bool forward = comp >= 0.0;
        if (!forward) { it.start_[i] = max[i]; it.steps_[i] = -1; }
      }
      auto order = axis_step_order(direction);
      it.axes_ = {order[2], order[1], order[0]};
    } else {
      it.axes_ = kAxisAll;
    }
    for (int i = 0; i < 3; ++i) it.sizes_[i] = static_cast<std::size_t>(sizes[i]);
    it.count_ = static_cast<std::size_t>(total);
    return it;
  }

  std::array<std::int32_t, 3> start_{};
  std::array<std::int32_t, 3> steps_{1, 1, 1};
  std::array<std::size_t, 3> sizes_{1, 1, 1};
  std::array<Axis, 3> axes_ = kAxisAll;
  std::size_t index_ = 0;
  std::size_t count_ = 0;
};

// Raycast result, ported from horizon-core BlockHit.
struct BlockHit {
  Vec3 location{};
  Direction direction = Direction::North;
  BlockPos block{};
  bool inside = false;
};

[[nodiscard]] inline BlockPos block_pos_containing(const Vec3& p) {
  return BlockPos{static_cast<std::int32_t>(std::floor(p.x)), static_cast<std::int32_t>(std::floor(p.y)), static_cast<std::int32_t>(std::floor(p.z))};
}

[[nodiscard]] inline BlockBoxIter between_closed_box(const AABB& box) {
  return BlockBoxIter::between_closed(block_pos_containing(box.min_position()), block_pos_containing(box.max_position()));
}

[[nodiscard]] inline BlockBoxIter between_box_corners_in_direction(const AABB& box, const Vec3& direction) {
  return BlockBoxIter::between_corners_in_direction(block_pos_containing(box.min_position()), block_pos_containing(box.max_position()), direction);
}

} // namespace facile::core
