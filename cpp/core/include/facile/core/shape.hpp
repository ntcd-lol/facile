#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "facile/core/block_box_iter.hpp"
#include "facile/core/jmath.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

struct VoxelShape;
struct ShapeIdentity;

[[nodiscard]] double shape_clamp(double value, double low, double high);
[[nodiscard]] std::size_t index(const std::array<std::size_t, 3>& sizes, std::size_t x, std::size_t y, std::size_t z);
[[nodiscard]] std::optional<BlockHit> clip_boxes(const std::vector<AABB>& boxes, const Vec3& start, const Vec3& end,
                                                const BlockPos& block);

enum class ShapeError { InvalidCoordinates, InvalidOccupancy, TooLarge, UnboundedBoolean, InvalidBounds };

// Truth table indexed by (first << 1) | second. Names avoid Windows' FALSE macro.
struct ShapeOp {
  std::uint8_t bits = 0;
  constexpr ShapeOp() = default;
  constexpr explicit ShapeOp(std::uint8_t value) : bits(value & 0x0F) {}

  static constexpr ShapeOp kFalse() { return ShapeOp(0); }
  static constexpr ShapeOp kAnd() { return ShapeOp(8); }
  static constexpr ShapeOp kOr() { return ShapeOp(14); }
  static constexpr ShapeOp kXor() { return ShapeOp(6); }
  static constexpr ShapeOp kOnlyFirst() { return ShapeOp(4); }
  static constexpr ShapeOp kOnlySecond() { return ShapeOp(2); }
  static constexpr ShapeOp from_truth_table(std::uint8_t value) { return ShapeOp(value); }

  [[nodiscard]] constexpr bool apply(bool first, bool second) const {
    const unsigned index = (first ? 2u : 0u) + (second ? 1u : 0u);
    return (bits & (1u << index)) != 0;
  }
  [[nodiscard]] std::optional<ShapeError> validate() const {
    if (apply(false, false)) return ShapeError::UnboundedBoolean;
    return std::nullopt;
  }
};

template <class T>
struct ShapeResult {
  std::shared_ptr<T> value;
  std::optional<ShapeError> error;

  static ShapeResult success(T value_) {
    ShapeResult result;
    result.value = std::make_shared<T>(std::move(value_));
    return result;
  }
  static ShapeResult failure(ShapeError error_) {
    ShapeResult result;
    result.error = error_;
    return result;
  }
  [[nodiscard]] bool is_ok() const { return value != nullptr; }
  [[nodiscard]] bool is_err() const { return error.has_value(); }
  [[nodiscard]] T& operator*() { return *value; }
  [[nodiscard]] const T& operator*() const { return *value; }
  [[nodiscard]] T* operator->() { return value.get(); }
  [[nodiscard]] const T* operator->() const { return value.get(); }
};

struct ShapeBoolResult {
  std::optional<bool> value;
  std::optional<ShapeError> error;
  [[nodiscard]] bool is_ok() const { return value.has_value(); }
  [[nodiscard]] bool is_err() const { return error.has_value(); }
};

// Three axes' boundaries in one allocation, as in horizon-core's Coords.
struct Coords {
  std::vector<double> values;
  std::array<std::size_t, 4> starts{0, 0, 0, 0};

  static Coords from_axes(const std::array<std::vector<double>, 3>& axes) {
    Coords result;
    for (std::size_t i = 0; i < 3; ++i) result.starts[i + 1] = result.starts[i] + axes[i].size();
    result.values.reserve(result.starts[3]);
    for (const auto& axis : axes) result.values.insert(result.values.end(), axis.begin(), axis.end());
    return result;
  }

  [[nodiscard]] std::span<const double> axis(std::size_t index) const {
    return std::span<const double>(values.data() + starts[index], starts[index + 1] - starts[index]);
  }

  [[nodiscard]] Coords moved(const Vec3& offset) const {
    const double delta[3] = {offset.x, offset.y, offset.z};
    Coords result;
    result.starts = starts;
    result.values.reserve(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
      const std::size_t axis = i < starts[1] ? 0 : (i < starts[2] ? 1 : 2);
      result.values.push_back(values[i] + delta[axis]);
    }
    return result;
  }

  [[nodiscard]] std::array<std::vector<double>, 3> to_vecs() const {
    std::array<std::vector<double>, 3> result;
    for (std::size_t i = 0; i < 3; ++i) {
      const auto span = axis(i);
      result[i].assign(span.begin(), span.end());
    }
    return result;
  }
};

/// Immutable discrete occupancy with exact double boundaries. Ported from
/// horizon-core geometry::VoxelShape and its create/face/join submodules.
struct VoxelShape {
  std::shared_ptr<ShapeIdentity> identity;
  Coords coords;
  std::vector<std::uint64_t> occupancy;
  bool cube = false;
  std::array<bool, 3> coordinate_cubes{false, false, false};
  std::vector<AABB> boxes_;
  std::optional<AABB> bounds_;
  std::array<std::int32_t, 3> discrete_min{0, 0, 0};
  std::array<std::int32_t, 3> discrete_max{0, 0, 0};

  VoxelShape() : identity(std::make_shared<ShapeIdentity>()) {}

  static ShapeResult<VoxelShape> from_grid(const std::array<std::vector<double>, 3>& coords,
                                           const std::vector<bool>& occupied);
  static ShapeResult<VoxelShape> from_cube(const std::array<std::size_t, 3>& sizes,
                                           const std::vector<bool>& occupied);
  static ShapeResult<VoxelShape> from_mixed_grid(const std::array<std::vector<double>, 3>& coords,
                                                 const std::vector<bool>& occupied,
                                                 const std::array<bool, 3>& coordinate_cubes);
  static ShapeResult<VoxelShape> from_box(const AABB& aabb);
  static ShapeResult<VoxelShape> build(const std::array<std::vector<double>, 3>& coords,
                                       const std::vector<bool>& occupied, bool cube,
                                       const std::array<bool, 3>& coordinate_cubes);

  static VoxelShape empty();
  static const VoxelShape& empty_ref();
  static VoxelShape block();
  static const VoxelShape& block_ref();

  [[nodiscard]] bool is_empty() const { return !bounds_.has_value(); }
  [[nodiscard]] bool is_empty_identity() const { return same_identity(empty_ref()); }
  [[nodiscard]] bool is_block() const { return same_identity(block_ref()); }
  [[nodiscard]] bool same_identity(const VoxelShape& other) const { return identity.get() == other.identity.get(); }
  [[nodiscard]] VoxelShape fresh_identity() const {
    VoxelShape result = *this;
    result.identity = std::make_shared<ShapeIdentity>();
    return result;
  }
  [[nodiscard]] std::array<bool, 3> cube_coordinate_axes() const { return coordinate_cubes; }
  [[nodiscard]] bool is_cube() const { return cube; }
  [[nodiscard]] std::span<const double> coordinates(std::size_t axis) const { return coords.axis(axis); }
  [[nodiscard]] std::array<std::size_t, 3> sizes() const { return sizes_; }
  [[nodiscard]] std::span<const AABB> boxes() const { return std::span<const AABB>(boxes_.data(), boxes_.size()); }
  [[nodiscard]] std::optional<AABB> bounds() const { return bounds_; }
  [[nodiscard]] std::pair<std::array<std::int32_t, 3>, std::array<std::int32_t, 3>> discrete_bounds() const {
    return {discrete_min, discrete_max};
  }

  [[nodiscard]] bool is_full(std::int32_t x, std::int32_t y, std::int32_t z) const {
    if (x < 0 || y < 0 || z < 0 || static_cast<std::size_t>(x) >= sizes_[0] ||
        static_cast<std::size_t>(y) >= sizes_[1] || static_cast<std::size_t>(z) >= sizes_[2]) {
      return false;
    }
    const std::size_t bit = index(sizes_, static_cast<std::size_t>(x), static_cast<std::size_t>(y),
                                  static_cast<std::size_t>(z));
    return (occupancy[bit / 64] & (std::uint64_t{1} << (bit % 64))) != 0;
  }

  [[nodiscard]] std::int32_t find_index(std::size_t axis, double value) const {
    if (cube) {
      return jmath::floor_i32(shape_clamp(value * static_cast<double>(sizes_[axis]), -1.0,
                                          static_cast<double>(sizes_[axis])));
    }
    const auto values = coords.axis(axis);
    std::size_t start = 0;
    std::size_t end = values.size();
    while (start < end) {
      const std::size_t middle = start + (end - start) / 2;
      if (value < values[middle]) end = middle;
      else start = middle + 1;
    }
    return static_cast<std::int32_t>(start) - 1;
  }

  [[nodiscard]] double min(std::size_t axis) const {
    const std::int32_t i = discrete_min[axis];
    if (i >= static_cast<std::int32_t>(sizes_[axis])) return std::numeric_limits<double>::infinity();
    return coords.axis(axis)[static_cast<std::size_t>(i)];
  }
  [[nodiscard]] double max(std::size_t axis) const {
    const std::int32_t i = discrete_max[axis];
    if (i <= 0) return -std::numeric_limits<double>::infinity();
    return coords.axis(axis)[static_cast<std::size_t>(i)];
  }

  [[nodiscard]] std::array<std::int32_t, 3> column_position(std::size_t axis, double first, double second) const {
    const std::size_t a = (axis + 1) % 3;
    const std::size_t b = (axis + 2) % 3;
    std::array<std::int32_t, 3> position{0, 0, 0};
    position[a] = find_index(a, first);
    position[b] = find_index(b, second);
    return position;
  }

  [[nodiscard]] double min_at(std::size_t axis, double first, double second) const {
    auto position = column_position(axis, first, second);
    for (std::size_t i = 0; i < sizes_[axis]; ++i) {
      position[axis] = static_cast<std::int32_t>(i);
      if (is_full(position[0], position[1], position[2])) return coords.axis(axis)[i];
    }
    return std::numeric_limits<double>::infinity();
  }
  [[nodiscard]] double max_at(std::size_t axis, double first, double second) const {
    auto position = column_position(axis, first, second);
    for (std::size_t i = sizes_[axis]; i-- > 0;) {
      position[axis] = static_cast<std::int32_t>(i);
      if (is_full(position[0], position[1], position[2])) return coords.axis(axis)[i + 1];
    }
    return -std::numeric_limits<double>::infinity();
  }

  [[nodiscard]] VoxelShape moved(const Vec3& offset) const {
    if (is_empty()) return empty();
    VoxelShape result = *this;
    result.identity = std::make_shared<ShapeIdentity>();
    result.cube = false;
    result.coordinate_cubes = {false, false, false};
    result.coords = coords.moved(offset);
    result.boxes_.clear();
    result.boxes_.reserve(boxes_.size());
    for (const auto& box : boxes_) result.boxes_.push_back(box.move_by(offset));
    result.bounds_ = bounds_ ? std::optional<AABB>{bounds_->move_by(offset)} : std::nullopt;
    return result;
  }

  [[nodiscard]] double collide(std::size_t axis, const AABB& aabb, double amount) const {
    if (is_empty()) return amount;
    if (std::abs(amount) < kCollisionEpsilon) return 0.0;
    const std::size_t p = (axis + 1) % 3;
    const std::size_t q = (axis + 2) % 3;
    const std::int32_t p_start = std::max<std::int32_t>(0, find_index(p, aabb.min(static_cast<int>(p)) + kCollisionEpsilon));
    const std::int32_t p_end = std::min<std::int32_t>(find_index(p, aabb.max(static_cast<int>(p)) - kCollisionEpsilon) + 1,
                                                     static_cast<std::int32_t>(sizes_[p]));
    const std::int32_t q_start = std::max<std::int32_t>(0, find_index(q, aabb.min(static_cast<int>(q)) + kCollisionEpsilon));
    const std::int32_t q_end = std::min<std::int32_t>(find_index(q, aabb.max(static_cast<int>(q)) - kCollisionEpsilon) + 1,
                                                     static_cast<std::int32_t>(sizes_[q]));
    const auto occupied_layer = [&](std::int32_t layer) {
      for (std::int32_t u = p_start; u < p_end; ++u) {
        for (std::int32_t v = q_start; v < q_end; ++v) {
          std::array<std::int32_t, 3> cell{0, 0, 0};
          cell[axis] = layer;
          cell[p] = u;
          cell[q] = v;
          if (is_full(cell[0], cell[1], cell[2])) return true;
        }
      }
      return false;
    };
    if (amount > 0.0) {
      const std::int32_t start = find_index(axis, aabb.max(static_cast<int>(axis)) - kCollisionEpsilon) + 1;
      for (std::int32_t layer = start; layer < static_cast<std::int32_t>(sizes_[axis]); ++layer) {
        if (occupied_layer(layer)) {
          const double distance = coords.axis(axis)[static_cast<std::size_t>(layer)] - aabb.max(static_cast<int>(axis));
          return distance >= -kCollisionEpsilon ? java_min(amount, distance) : amount;
        }
      }
    } else if (amount < 0.0) {
      const std::int32_t start = find_index(axis, aabb.min(static_cast<int>(axis)) + kCollisionEpsilon);
      for (std::int32_t layer = start; layer-- > 0;) {
        if (occupied_layer(layer)) {
          const double distance = coords.axis(axis)[static_cast<std::size_t>(layer + 1)] - aabb.min(static_cast<int>(axis));
          return distance <= kCollisionEpsilon ? java_max(amount, distance) : amount;
        }
      }
    }
    return amount;
  }

  static double collide_all(std::size_t axis, const AABB& aabb, const std::vector<const VoxelShape*>& shapes,
                            double amount) {
    for (const VoxelShape* shape : shapes) {
      if (std::abs(amount) < kCollisionEpsilon) return 0.0;
      amount = shape->collide(axis, aabb, amount);
    }
    return amount;
  }

  [[nodiscard]] std::optional<BlockHit> clip(const Vec3& start, const Vec3& end, const BlockPos& block) const {
    if (is_empty()) return std::nullopt;
    const Vec3 delta = end - start;
    if (delta.length_squared() < kCollisionEpsilon) return std::nullopt;
    const Vec3 nudged = start + delta.scale(0.001);
    const std::int32_t x = find_index(0, nudged.x - static_cast<double>(block.x));
    const std::int32_t y = find_index(1, nudged.y - static_cast<double>(block.y));
    const std::int32_t z = find_index(2, nudged.z - static_cast<double>(block.z));
    if (is_full(x, y, z)) {
      return BlockHit{nudged, direction_opposite(direction_approximate_nearest(delta)), block, true};
    }
    return clip_boxes(boxes_, start, end, block);
  }

  [[nodiscard]] std::optional<Vec3> closest_point(const Vec3& point) const {
    std::optional<Vec3> best;
    for (const AABB& box : boxes_) {
      const Vec3 candidate{shape_clamp(point.x, box.min_x, box.max_x),
                           shape_clamp(point.y, box.min_y, box.max_y),
                           shape_clamp(point.z, box.min_z, box.max_z)};
      if (!best || point.distance_squared(candidate) < point.distance_squared(*best)) best = candidate;
    }
    return best;
  }

  [[nodiscard]] std::vector<std::array<double, 6>> edges() const {
    std::vector<std::array<double, 6>> result;
    for (const std::size_t axis : {std::size_t{2}, std::size_t{1}, std::size_t{0}}) {
      const std::size_t a = (axis + 1) % 3;
      const std::size_t b = (axis + 2) % 3;
      for (std::size_t u = 0; u <= sizes_[a]; ++u) {
        for (std::size_t v = 0; v <= sizes_[b]; ++v) {
          std::optional<std::size_t> start;
          for (std::size_t t = 0; t <= sizes_[axis]; ++t) {
            int count = 0;
            int odd = 0;
            for (int du = 0; du <= 1; ++du) {
              for (int dv = 0; dv <= 1; ++dv) {
                std::array<std::int32_t, 3> p{0, 0, 0};
                p[axis] = static_cast<std::int32_t>(t);
                p[a] = static_cast<std::int32_t>(u) + du - 1;
                p[b] = static_cast<std::int32_t>(v) + dv - 1;
                if (is_full(p[0], p[1], p[2])) {
                  ++count;
                  odd ^= du ^ dv;
                }
              }
            }
            const bool edge = count == 1 || count == 3 || (count == 2 && odd == 0);
            if (edge) {
              if (!start) start = t;
            } else if (start) {
              std::array<double, 3> from{0, 0, 0};
              std::array<double, 3> to{0, 0, 0};
              from[a] = coordinates(a)[u];
              from[b] = coordinates(b)[v];
              to[a] = from[a];
              to[b] = from[b];
              from[axis] = coordinates(axis)[*start];
              to[axis] = coordinates(axis)[t];
              result.push_back({from[0], from[1], from[2], to[0], to[1], to[2]});
              start.reset();
            }
          }
        }
      }
    }
    return result;
  }

  ShapeResult<VoxelShape> with_discrete_bounds(const std::array<std::int32_t, 3>& min,
                                               const std::array<std::int32_t, 3>& max) const;
  ShapeResult<VoxelShape> optimized() const;
  ShapeResult<VoxelShape> join(const VoxelShape& other, ShapeOp operation) const;
  ShapeResult<VoxelShape> join_unoptimized(const VoxelShape& other, ShapeOp operation) const;
  ShapeBoolResult join_is_not_empty(const VoxelShape& other, ShapeOp operation) const;
  ShapeResult<VoxelShape> face_shape(Direction direction) const;
  ShapeResult<VoxelShape> face_shape_transient(Direction direction) const;
  ShapeResult<VoxelShape> calculate_face(Direction direction) const;

  [[nodiscard]] std::vector<AABB> decompose() const;

 private:
  // Preserve the Rust field name while exposing sizes() above.
  std::array<std::size_t, 3> sizes_{1, 1, 1};
};

struct ShapeIdentity {
  std::mutex face_mutex;
  std::array<std::shared_ptr<ShapeResult<VoxelShape>>, 6> faces;
};

[[nodiscard]] inline double shape_clamp(double value, double low, double high) {
  if (value < low) return low;
  return java_min(value, high);
}

[[nodiscard]] inline std::optional<std::size_t> checked_volume(const std::array<std::size_t, 3>& sizes) {
  std::size_t count = 1;
  for (const std::size_t size : sizes) {
    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) return std::nullopt;
    count *= size;
  }
  if (count > 1'048'576) return std::nullopt;
  return count;
}

[[nodiscard]] inline std::size_t index(const std::array<std::size_t, 3>& sizes, std::size_t x, std::size_t y,
                                       std::size_t z) {
  return (x * sizes[1] + y) * sizes[2] + z;
}

[[nodiscard]] inline bool full(const std::vector<std::uint64_t>& bits, std::size_t i) {
  return (bits[i / 64] & (std::uint64_t{1} << (i % 64))) != 0;
}

[[nodiscard]] inline bool strip_full(const std::vector<std::uint64_t>& bits, const std::array<std::size_t, 3>& sizes,
                                     std::size_t x, std::size_t y, std::size_t min, std::size_t max) {
  for (std::size_t z = min; z < max; ++z) {
    if (!full(bits, index(sizes, x, y, z))) return false;
  }
  return true;
}

inline void clear_strip(std::vector<std::uint64_t>& bits, const std::array<std::size_t, 3>& sizes, std::size_t x,
                        std::size_t y, std::size_t min, std::size_t max) {
  for (std::size_t z = min; z < max; ++z) {
    const std::size_t i = index(sizes, x, y, z);
    bits[i / 64] &= ~(std::uint64_t{1} << (i % 64));
  }
}

struct ClipFace {
  std::size_t axis = 0;
  int sign = 0;
};

[[nodiscard]] inline Direction face_direction(const ClipFace& face) {
  if (face.axis == 0) return face.sign < 0 ? Direction::West : Direction::East;
  if (face.axis == 1) return face.sign < 0 ? Direction::Down : Direction::Up;
  return face.sign < 0 ? Direction::North : Direction::South;
}

[[nodiscard]] inline std::optional<ClipFace> aabb_clip_face(const AABB& box, const Vec3& start, const Vec3& end,
                                                            double& best) {
  const Vec3 delta = end - start;
  const double origins[3] = {start.x, start.y, start.z};
  const double steps[3] = {delta.x, delta.y, delta.z};
  const double lower[3] = {box.min_x, box.min_y, box.min_z};
  const double upper[3] = {box.max_x, box.max_y, box.max_z};
  std::optional<ClipFace> result;
  for (std::size_t i = 0; i < 3; ++i) {
    const std::size_t j = (i + 1) % 3;
    const std::size_t k = (i + 2) % 3;
    double plane = 0.0;
    int sign = 0;
    if (steps[i] > kCollisionEpsilon) {
      plane = lower[i];
      sign = -1;
    } else if (steps[i] < -kCollisionEpsilon) {
      plane = upper[i];
      sign = 1;
    } else {
      continue;
    }
    const double t = (plane - origins[i]) / steps[i];
    const double u = origins[j] + t * steps[j];
    const double v = origins[k] + t * steps[k];
    if (0.0 < t && t < best && lower[j] - kCollisionEpsilon < u && u < upper[j] + kCollisionEpsilon &&
        lower[k] - kCollisionEpsilon < v && v < upper[k] + kCollisionEpsilon) {
      best = t;
      result = ClipFace{i, sign};
    }
  }
  return result;
}

[[nodiscard]] inline std::optional<BlockHit> clip_boxes(const std::vector<AABB>& boxes, const Vec3& start,
                                                       const Vec3& end, const BlockPos& block) {
  const Vec3 delta = end - start;
  const Vec3 block_origin{static_cast<double>(block.x), static_cast<double>(block.y), static_cast<double>(block.z)};
  double best = 1.0;
  std::optional<ClipFace> result;
  for (const AABB& box : boxes) {
    if (auto face = aabb_clip_face(box.move_by(block_origin), start, end, best)) result = face;
  }
  if (!result) return std::nullopt;
  return BlockHit{start + delta.scale(best), face_direction(*result), block, false};
}

inline std::size_t round_small(double value) {
  const double lower = std::floor(value);
  return static_cast<std::size_t>(value - lower >= 0.5 ? lower + 1.0 : lower);
}

[[nodiscard]] inline std::optional<std::uint32_t> find_bits(double min, double max) {
  if (min < -kCollisionEpsilon || max > 1.0000001) return std::nullopt;
  for (std::uint32_t bits = 0; bits <= 3; ++bits) {
    const double size = static_cast<double>(1u << bits);
    const double lo = min * size;
    const double hi = max * size;
    if (std::abs(lo - static_cast<double>(round_small(lo))) < kCollisionEpsilon * size &&
        std::abs(hi - static_cast<double>(round_small(hi))) < kCollisionEpsilon * size) {
      return bits;
    }
  }
  return std::nullopt;
}

inline ShapeResult<VoxelShape> VoxelShape::build(const std::array<std::vector<double>, 3>& coords,
                                                const std::vector<bool>& occupied, bool cube,
                                                const std::array<bool, 3>& coordinate_cubes) {
  for (const auto& axis : coords) {
    if (axis.empty() || axis.size() > 1'048'577 ||
        std::any_of(axis.begin(), axis.end(), [](double value) { return std::isnan(value); })) {
      return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
    }
    for (std::size_t i = 1; i < axis.size(); ++i) {
      if (axis[i - 1] >= axis[i]) return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
    }
  }
  std::array<std::size_t, 3> sizes{coords[0].size() - 1, coords[1].size() - 1, coords[2].size() - 1};
  const auto count = checked_volume(sizes);
  if (!count || *count != occupied.size()) {
    return ShapeResult<VoxelShape>::failure(ShapeError::InvalidOccupancy);
  }

  VoxelShape shape;
  shape.coords = Coords::from_axes(coords);
  shape.sizes_ = sizes;
  shape.occupancy.assign((*count + 63) / 64, 0);
  shape.cube = cube;
  shape.coordinate_cubes = coordinate_cubes;
  shape.discrete_min = {static_cast<std::int32_t>(sizes[0]), static_cast<std::int32_t>(sizes[1]),
                        static_cast<std::int32_t>(sizes[2])};
  shape.discrete_max = {0, 0, 0};
  for (std::size_t i = 0; i < occupied.size(); ++i) {
    if (!occupied[i]) continue;
    shape.occupancy[i / 64] |= std::uint64_t{1} << (i % 64);
    const std::array<std::int32_t, 3> position{
        static_cast<std::int32_t>(i / (sizes[1] * sizes[2])),
        static_cast<std::int32_t>(i / sizes[2] % sizes[1]),
        static_cast<std::int32_t>(i % sizes[2]),
    };
    for (std::size_t axis = 0; axis < 3; ++axis) {
      shape.discrete_min[axis] = std::min(shape.discrete_min[axis], position[axis]);
      shape.discrete_max[axis] = std::max(shape.discrete_max[axis], position[axis] + 1);
    }
  }
  shape.boxes_ = shape.decompose();
  if (!shape.boxes_.empty()) {
    AABB combined = shape.boxes_.front();
    for (std::size_t i = 1; i < shape.boxes_.size(); ++i) combined = combined.union_bounds(shape.boxes_[i]);
    shape.bounds_ = combined;
  }
  return ShapeResult<VoxelShape>::success(std::move(shape));
}

inline ShapeResult<VoxelShape> VoxelShape::from_grid(const std::array<std::vector<double>, 3>& coords,
                                                    const std::vector<bool>& occupied) {
  return build(coords, occupied, false, {false, false, false});
}

inline ShapeResult<VoxelShape> VoxelShape::from_cube(const std::array<std::size_t, 3>& sizes,
                                                    const std::vector<bool>& occupied) {
  if (std::find(sizes.begin(), sizes.end(), 0) != sizes.end()) {
    return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
  }
  const auto count = checked_volume(sizes);
  if (!count || *count != occupied.size()) return ShapeResult<VoxelShape>::failure(ShapeError::InvalidOccupancy);
  std::array<std::vector<double>, 3> coords;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    coords[axis].reserve(sizes[axis] + 1);
    for (std::size_t i = 0; i <= sizes[axis]; ++i) {
      coords[axis].push_back(static_cast<double>(i) / static_cast<double>(sizes[axis]));
    }
  }
  return build(coords, occupied, true, {true, true, true});
}

inline ShapeResult<VoxelShape> VoxelShape::from_mixed_grid(const std::array<std::vector<double>, 3>& coords,
                                                          const std::vector<bool>& occupied,
                                                          const std::array<bool, 3>& coordinate_cubes) {
  for (std::size_t i = 0; i < 3; ++i) {
    if (!coordinate_cubes[i]) continue;
    const std::size_t axis_size = coords[i].size() == 0 ? 0 : coords[i].size() - 1;
    if (axis_size == 0) return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
    for (std::size_t j = 0; j < coords[i].size(); ++j) {
      const double expected = static_cast<double>(j) / static_cast<double>(axis_size);
      if (std::bit_cast<std::uint64_t>(coords[i][j]) != std::bit_cast<std::uint64_t>(expected)) {
        return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
      }
    }
  }
  return build(coords, occupied, false, coordinate_cubes);
}

inline const VoxelShape& VoxelShape::empty_ref() {
  static const VoxelShape shape = [] {
    auto result = from_grid({std::vector<double>{0.0}, std::vector<double>{0.0}, std::vector<double>{0.0}}, {});
    if (!result.is_ok()) std::abort();
    return std::move(*result.value);
  }();
  return shape;
}

inline VoxelShape VoxelShape::empty() { return empty_ref(); }

inline const VoxelShape& VoxelShape::block_ref() {
  static const VoxelShape shape = [] {
    auto result = from_cube({1, 1, 1}, std::vector<bool>{true});
    if (!result.is_ok()) std::abort();
    return std::move(*result.value);
  }();
  return shape;
}

inline VoxelShape VoxelShape::block() { return block_ref(); }

inline ShapeResult<VoxelShape> VoxelShape::with_discrete_bounds(const std::array<std::int32_t, 3>& min,
                                                               const std::array<std::int32_t, 3>& max) const {
  const bool in_range = [&] {
    for (std::size_t i = 0; i < 3; ++i) {
      if (min[i] < 0 || min[i] > static_cast<std::int32_t>(sizes_[i]) || max[i] < 0 ||
          max[i] > static_cast<std::int32_t>(sizes_[i])) {
        return false;
      }
    }
    return true;
  }();
  const bool join_sentinel = min == std::array<std::int32_t, 3>{std::numeric_limits<std::int32_t>::max(),
                                                               std::numeric_limits<std::int32_t>::max(),
                                                               std::numeric_limits<std::int32_t>::max()} &&
                             max == std::array<std::int32_t, 3>{std::numeric_limits<std::int32_t>::min() + 1,
                                                                std::numeric_limits<std::int32_t>::min() + 1,
                                                                std::numeric_limits<std::int32_t>::min() + 1};
  if ((!in_range && !join_sentinel) ||
      (!is_empty() && (min != discrete_min || max != discrete_max))) {
    return ShapeResult<VoxelShape>::failure(ShapeError::InvalidBounds);
  }
  VoxelShape result = *this;
  if (min != discrete_min || max != discrete_max) result.identity = std::make_shared<ShapeIdentity>();
  result.discrete_min = min;
  result.discrete_max = max;
  return ShapeResult<VoxelShape>::success(std::move(result));
}

inline std::vector<AABB> VoxelShape::decompose() const {
  std::vector<std::uint64_t> remaining = occupancy;
  std::vector<AABB> result;
  const auto [nx, ny, nz] = sizes_;
  for (std::size_t y = 0; y < ny; ++y) {
    for (std::size_t x = 0; x < nx; ++x) {
      std::optional<std::size_t> run;
      for (std::size_t z = 0; z <= nz; ++z) {
        if (z < nz && full(remaining, index(sizes_, x, y, z))) {
          if (!run) run = z;
          continue;
        }
        if (!run) continue;
        const std::size_t z_start = *run;
        run.reset();
        clear_strip(remaining, sizes_, x, y, z_start, z);
        std::size_t x_end = x + 1;
        while (x_end < nx && strip_full(remaining, sizes_, x_end, y, z_start, z)) {
          clear_strip(remaining, sizes_, x_end, y, z_start, z);
          ++x_end;
        }
        std::size_t y_end = y + 1;
        while (y_end < ny) {
          bool all = true;
          for (std::size_t u = x; u < x_end; ++u) {
            if (!strip_full(remaining, sizes_, u, y_end, z_start, z)) {
              all = false;
              break;
            }
          }
          if (!all) break;
          for (std::size_t u = x; u < x_end; ++u) clear_strip(remaining, sizes_, u, y_end, z_start, z);
          ++y_end;
        }
        result.push_back(AABB{coords.axis(0)[x], coords.axis(1)[y], coords.axis(2)[z_start],
                              coords.axis(0)[x_end], coords.axis(1)[y_end], coords.axis(2)[z]});
      }
    }
  }
  return result;
}

inline ShapeResult<VoxelShape> VoxelShape::from_box(const AABB& aabb) {
  if (aabb.has_nan()) return ShapeResult<VoxelShape>::failure(ShapeError::InvalidCoordinates);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (aabb.max(static_cast<int>(axis)) - aabb.min(static_cast<int>(axis)) < kCollisionEpsilon) {
      return ShapeResult<VoxelShape>::success(empty());
    }
  }
  std::array<std::optional<std::uint32_t>, 3> bits;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    bits[axis] = find_bits(aabb.min(static_cast<int>(axis)), aabb.max(static_cast<int>(axis)));
  }
  if (std::any_of(bits.begin(), bits.end(), [](const auto& value) { return !value.has_value(); })) {
    std::array<std::vector<double>, 3> coords;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      coords[axis] = {aabb.min(static_cast<int>(axis)), aabb.max(static_cast<int>(axis))};
    }
    return from_grid(coords, std::vector<bool>{true});
  }
  const std::array<std::uint32_t, 3> resolved{bits[0].value(), bits[1].value(), bits[2].value()};
  if (resolved == std::array<std::uint32_t, 3>{0, 0, 0}) return ShapeResult<VoxelShape>::success(block());
  std::array<std::size_t, 3> sizes;
  std::array<std::size_t, 3> lo;
  std::array<std::size_t, 3> hi;
  for (std::size_t i = 0; i < 3; ++i) {
    sizes[i] = std::size_t{1} << resolved[i];
    lo[i] = round_small(aabb.min(static_cast<int>(i)) * static_cast<double>(sizes[i]));
    hi[i] = round_small(aabb.max(static_cast<int>(i)) * static_cast<double>(sizes[i]));
  }
  std::vector<bool> occupied(sizes[0] * sizes[1] * sizes[2], false);
  for (std::size_t x = 0; x < sizes[0]; ++x) {
    for (std::size_t y = 0; y < sizes[1]; ++y) {
      for (std::size_t z = 0; z < sizes[2]; ++z) {
        occupied[index(sizes, x, y, z)] = x >= lo[0] && x < hi[0] && y >= lo[1] && y < hi[1] && z >= lo[2] && z < hi[2];
      }
    }
  }
  auto result = from_cube(sizes, occupied);
  if (!result.is_ok()) return result;
  return result->with_discrete_bounds({static_cast<std::int32_t>(lo[0]), static_cast<std::int32_t>(lo[1]),
                                       static_cast<std::int32_t>(lo[2])},
                                      {static_cast<std::int32_t>(hi[0]), static_cast<std::int32_t>(hi[1]),
                                       static_cast<std::int32_t>(hi[2])});
}

inline ShapeResult<VoxelShape> VoxelShape::optimized() const {
  VoxelShape result = empty();
  for (const AABB& box : boxes_) {
    auto part = from_box(box);
    if (!part.is_ok()) return part;
    auto joined = result.join_unoptimized(*part.value, ShapeOp::kOr());
    if (!joined.is_ok()) return joined;
    result = *joined.value;
  }
  return ShapeResult<VoxelShape>::success(std::move(result));
}

inline ShapeResult<VoxelShape> VoxelShape::join(const VoxelShape& other, ShapeOp operation) const {
  auto joined = join_unoptimized(other, operation);
  if (!joined.is_ok()) return joined;
  return joined->optimized();
}

namespace detail_shape {

struct Merger {
  std::vector<double> coords;
  std::vector<std::int32_t> first;
  std::vector<std::int32_t> second;
  bool cube_range = false;
  bool discrete_cube = false;
};

[[nodiscard]] inline std::size_t gcd(std::size_t a, std::size_t b) {
  while (b != 0) {
    const std::size_t r = a % b;
    a = b;
    b = r;
  }
  return a;
}

[[nodiscard]] inline Merger disjoint(const std::vector<double>& lower, const std::vector<double>& upper, bool swap) {
  Merger result;
  const std::size_t nl = lower.size();
  const std::size_t nu = upper.size();
  result.coords.reserve(nl + nu);
  result.first.reserve(nl + nu - 1);
  result.second.reserve(nl + nu - 1);
  result.coords.insert(result.coords.end(), lower.begin(), lower.end());
  result.coords.insert(result.coords.end(), upper.begin(), upper.end());
  for (std::size_t i = 0; i < nl; ++i) {
    result.first.push_back(static_cast<std::int32_t>(i));
    result.second.push_back(-1);
  }
  for (std::size_t i = 0; i + 1 < nu; ++i) {
    result.first.push_back(static_cast<std::int32_t>(nl) - 1);
    result.second.push_back(static_cast<std::int32_t>(i));
  }
  if (swap) std::swap(result.first, result.second);
  return result;
}

inline ShapeResult<Merger> merge_axis(std::size_t multiplier, std::span<const double> a, std::span<const double> b,
                                      bool a_cube, bool b_cube, bool only_first, bool only_second) {
  const std::size_t na = a.size() - 1;
  const std::size_t nb = b.size() - 1;
  if (a_cube && b_cube) {
    const std::size_t divisor = gcd(na, nb);
    if (divisor != 0 && na / divisor <= std::numeric_limits<std::size_t>::max() / nb) {
      const std::size_t lcm = (na / divisor) * nb;
      if (lcm != 0 && multiplier <= std::numeric_limits<std::size_t>::max() / lcm &&
          multiplier * lcm <= 256) {
        Merger result;
        result.cube_range = true;
        result.discrete_cube = true;
        for (std::size_t i = 0; i <= lcm; ++i) result.coords.push_back(static_cast<double>(i) / static_cast<double>(lcm));
        for (std::size_t i = 0; i < lcm; ++i) {
          result.first.push_back(static_cast<std::int32_t>(i / (nb / divisor)));
          result.second.push_back(static_cast<std::int32_t>(i / (na / divisor)));
        }
        return ShapeResult<Merger>::success(std::move(result));
      }
    }
  }
  if (a[na] < b[0] - kCollisionEpsilon) return ShapeResult<Merger>::success(disjoint(
      std::vector<double>(a.begin(), a.end()), std::vector<double>(b.begin(), b.end()), false));
  if (b[nb] < a[0] - kCollisionEpsilon) return ShapeResult<Merger>::success(disjoint(
      std::vector<double>(b.begin(), b.end()), std::vector<double>(a.begin(), a.end()), true));
  if (a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin())) {
    Merger result;
    result.coords.assign(a.begin(), a.end());
    for (std::size_t i = 0; i < na; ++i) {
      result.first.push_back(static_cast<std::int32_t>(i));
      result.second.push_back(static_cast<std::int32_t>(i));
    }
    result.cube_range = a_cube;
    result.discrete_cube = false;
    return ShapeResult<Merger>::success(std::move(result));
  }

  Merger result;
  std::size_t i = 0;
  std::size_t j = 0;
  double last = std::numeric_limits<double>::quiet_NaN();
  while (i < a.size() || j < b.size()) {
    const bool a_end = i == a.size();
    const bool b_end = j == b.size();
    const bool choose_a = !a_end && (b_end || a[i] < b[j] + kCollisionEpsilon);
    if (choose_a) {
      ++i;
      if (!only_first && (j == 0 || b_end)) continue;
    } else {
      ++j;
      if (!only_second && (i == 0 || a_end)) continue;
    }
    const std::int32_t ai = static_cast<std::int32_t>(i) - 1;
    const std::int32_t bj = static_cast<std::int32_t>(j) - 1;
    const double value = choose_a ? a[i - 1] : b[j - 1];
    const bool replace = !std::isnan(last) && last >= value - kCollisionEpsilon;
    if (replace) {
      const std::size_t n = result.coords.size() - 1;
      result.first[n] = ai;
      result.second[n] = bj;
    } else {
      result.coords.push_back(value);
      result.first.push_back(ai);
      result.second.push_back(bj);
      last = value;
    }
  }
  if (result.coords.size() <= 1) {
    result.coords = std::vector<double>{0.0};
    result.first.clear();
    result.second.clear();
  } else {
    result.first.pop_back();
    result.second.pop_back();
  }
  return ShapeResult<Merger>::success(std::move(result));
}

} // namespace detail_shape

inline ShapeResult<std::array<detail_shape::Merger, 3>> mergers(const VoxelShape& self, const VoxelShape& other,
                                                                bool only_first, bool only_second) {
  using detail_shape::Merger;
  auto x = detail_shape::merge_axis(1, self.coords.axis(0), other.coords.axis(0), self.coordinate_cubes[0],
                                    other.coordinate_cubes[0], only_first, only_second);
  if (!x.is_ok()) return ShapeResult<std::array<Merger, 3>>::failure(*x.error);
  auto y = detail_shape::merge_axis(x->coords.size() - 1, self.coords.axis(1), other.coords.axis(1),
                                    self.coordinate_cubes[1], other.coordinate_cubes[1], only_first, only_second);
  if (!y.is_ok()) return ShapeResult<std::array<Merger, 3>>::failure(*y.error);
  const std::size_t x_size = x->coords.size() - 1;
  const std::size_t y_size = y->coords.size() - 1;
  if (y_size != 0 && x_size > std::numeric_limits<std::size_t>::max() / y_size) {
    return ShapeResult<std::array<Merger, 3>>::failure(ShapeError::TooLarge);
  }
  const std::size_t multiplier = x_size * y_size;
  auto z = detail_shape::merge_axis(multiplier, self.coords.axis(2), other.coords.axis(2),
                                    self.coordinate_cubes[2], other.coordinate_cubes[2], only_first, only_second);
  if (!z.is_ok()) return ShapeResult<std::array<Merger, 3>>::failure(*z.error);
  return ShapeResult<std::array<Merger, 3>>::success(
      std::array<Merger, 3>{std::move(*x.value), std::move(*y.value), std::move(*z.value)});
}

inline ShapeResult<VoxelShape> VoxelShape::join_unoptimized(const VoxelShape& other, ShapeOp operation) const {
  if (auto error = operation.validate()) return ShapeResult<VoxelShape>::failure(*error);
  if (same_identity(other)) {
    if (operation.apply(true, true)) return ShapeResult<VoxelShape>::success(*this);
    return ShapeResult<VoxelShape>::success(empty());
  }
  const bool only_first = operation.apply(true, false);
  const bool only_second = operation.apply(false, true);
  if (is_empty()) {
    return ShapeResult<VoxelShape>::success(only_second ? other : empty());
  }
  if (other.is_empty()) {
    return ShapeResult<VoxelShape>::success(only_first ? *this : empty());
  }
  auto merged = mergers(*this, other, only_first, only_second);
  if (!merged.is_ok()) return ShapeResult<VoxelShape>::failure(*merged.error);
  const auto& m = *merged.value;
  const std::array<std::size_t, 3> sizes{m[0].coords.size() - 1, m[1].coords.size() - 1, m[2].coords.size() - 1};
  const auto count = checked_volume(sizes);
  if (!count) return ShapeResult<VoxelShape>::failure(ShapeError::TooLarge);
  std::vector<bool> occupied(*count, false);
  for (std::size_t x = 0; x < sizes[0]; ++x) {
    for (std::size_t y = 0; y < sizes[1]; ++y) {
      for (std::size_t z = 0; z < sizes[2]; ++z) {
        const bool a = is_full(m[0].first[x], m[1].first[y], m[2].first[z]);
        const bool b = other.is_full(m[0].second[x], m[1].second[y], m[2].second[z]);
        occupied[index(sizes, x, y, z)] = operation.apply(a, b);
      }
    }
  }
  auto shape = build({m[0].coords, m[1].coords, m[2].coords}, occupied,
                     m[0].discrete_cube && m[1].discrete_cube && m[2].discrete_cube,
                     {m[0].cube_range, m[1].cube_range, m[2].cube_range});
  if (!shape.is_ok()) return shape;
  if (shape->is_empty()) {
    return shape->with_discrete_bounds({std::numeric_limits<std::int32_t>::max(), std::numeric_limits<std::int32_t>::max(),
                                        std::numeric_limits<std::int32_t>::max()},
                                       {std::numeric_limits<std::int32_t>::min() + 1,
                                        std::numeric_limits<std::int32_t>::min() + 1,
                                        std::numeric_limits<std::int32_t>::min() + 1});
  }
  return shape;
}

inline ShapeBoolResult VoxelShape::join_is_not_empty(const VoxelShape& other, ShapeOp operation) const {
  if (auto error = operation.validate()) return ShapeBoolResult{std::nullopt, error};
  const bool a_empty = is_empty();
  const bool b_empty = other.is_empty();
  if (a_empty || b_empty) return ShapeBoolResult{operation.apply(!a_empty, !b_empty), std::nullopt};
  if (same_identity(other)) return ShapeBoolResult{operation.apply(true, true), std::nullopt};
  const bool only_first = operation.apply(true, false);
  const bool only_second = operation.apply(false, true);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (max(axis) < other.min(axis) - kCollisionEpsilon || other.max(axis) < min(axis) - kCollisionEpsilon) {
      return ShapeBoolResult{only_first || only_second, std::nullopt};
    }
  }
  auto merged = mergers(*this, other, only_first, only_second);
  if (!merged.is_ok()) return ShapeBoolResult{std::nullopt, merged.error};
  const auto& m = *merged.value;
  const std::array<std::size_t, 3> sizes{m[0].coords.size() - 1, m[1].coords.size() - 1, m[2].coords.size() - 1};
  if (!checked_volume(sizes)) return ShapeBoolResult{std::nullopt, ShapeError::TooLarge};
  for (std::size_t x = 0; x < sizes[0]; ++x) {
    for (std::size_t y = 0; y < sizes[1]; ++y) {
      for (std::size_t z = 0; z < sizes[2]; ++z) {
        const bool a = is_full(m[0].first[x], m[1].first[y], m[2].first[z]);
        const bool b = other.is_full(m[0].second[x], m[1].second[y], m[2].second[z]);
        if (operation.apply(a, b)) return ShapeBoolResult{true, std::nullopt};
      }
    }
  }
  return ShapeBoolResult{false, std::nullopt};
}

[[nodiscard]] inline std::pair<std::size_t, bool> face_axis(Direction direction) {
  switch (direction) {
  case Direction::Down: return {1, false};
  case Direction::Up: return {1, true};
  case Direction::North: return {2, false};
  case Direction::South: return {2, true};
  case Direction::West: return {0, false};
  case Direction::East: return {0, true};
  }
  return {1, false};
}

inline ShapeResult<VoxelShape> VoxelShape::face_shape(Direction direction) const {
  const auto [axis, _] = face_axis(direction);
  if (is_empty() || (coords.axis(axis).size() == 2 && std::abs(coords.axis(axis)[0]) <= kCollisionEpsilon &&
                     std::abs(coords.axis(axis)[1] - 1.0) <= kCollisionEpsilon)) {
    return ShapeResult<VoxelShape>::success(*this);
  }
  std::lock_guard<std::mutex> lock(identity->face_mutex);
  auto& cache = identity->faces[static_cast<std::size_t>(direction)];
  if (!cache) cache = std::make_shared<ShapeResult<VoxelShape>>(calculate_face(direction));
  return *cache;
}

inline ShapeResult<VoxelShape> VoxelShape::face_shape_transient(Direction direction) const {
  const auto [axis, _] = face_axis(direction);
  if (is_empty() || (coords.axis(axis).size() == 2 && std::abs(coords.axis(axis)[0]) <= kCollisionEpsilon &&
                     std::abs(coords.axis(axis)[1] - 1.0) <= kCollisionEpsilon)) {
    return ShapeResult<VoxelShape>::success(*this);
  }
  std::shared_ptr<ShapeResult<VoxelShape>> cached;
  {
    std::lock_guard<std::mutex> lock(identity->face_mutex);
    cached = identity->faces[static_cast<std::size_t>(direction)];
  }
  if (cached) return *cached;
  return calculate_face(direction);
}

inline ShapeResult<VoxelShape> VoxelShape::calculate_face(Direction direction) const {
  const auto [axis, positive] = face_axis(direction);
  const std::int32_t face_index = find_index(axis, positive ? 0.9999999 : kCollisionEpsilon);
  std::array<std::int32_t, 3> starts{0, 0, 0};
  starts[axis] = face_index;
  std::array<std::int32_t, 3> ends{static_cast<std::int32_t>(sizes_[0]), static_cast<std::int32_t>(sizes_[1]),
                                   static_cast<std::int32_t>(sizes_[2])};
  ends[axis] = face_index + 1;
  std::array<std::int32_t, 3> min{};
  std::array<std::int32_t, 3> max{};
  for (std::size_t i = 0; i < 3; ++i) {
    min[i] = std::clamp(discrete_min[i], starts[i], ends[i]) - starts[i];
    max[i] = std::clamp(discrete_max[i], starts[i], ends[i]) - starts[i];
  }
  for (std::size_t i = 0; i < 3; ++i) {
    if (min[i] >= max[i]) return ShapeResult<VoxelShape>::success(empty());
  }

  auto axes = coords.to_vecs();
  axes[axis] = std::vector<double>{0.0, 1.0};
  const bool cube_like = std::all_of(axes.begin(), axes.end(), [](const std::vector<double>& values) {
    return values.size() == 2 && std::abs(values[0]) <= kCollisionEpsilon &&
           std::abs(values[1] - 1.0) <= kCollisionEpsilon;
  });
  if (cube_like) return ShapeResult<VoxelShape>::success(block());
  const std::array<std::size_t, 3> face_sizes{axes[0].size() - 1, axes[1].size() - 1, axes[2].size() - 1};
  const auto volume = checked_volume(face_sizes);
  if (!volume) return ShapeResult<VoxelShape>::failure(ShapeError::TooLarge);
  std::vector<bool> occupied(*volume, false);
  for (std::size_t x = 0; x < face_sizes[0]; ++x) {
    for (std::size_t y = 0; y < face_sizes[1]; ++y) {
      for (std::size_t z = 0; z < face_sizes[2]; ++z) {
        std::array<std::int32_t, 3> p{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                                      static_cast<std::int32_t>(z)};
        p[axis] = face_index;
        occupied[index(face_sizes, x, y, z)] = is_full(p[0], p[1], p[2]);
      }
    }
  }
  auto cubes = coordinate_cubes;
  cubes[axis] = true;
  auto result = build(axes, occupied, false, cubes);
  if (!result.is_ok()) return result;
  result->discrete_min = min;
  result->discrete_max = max;
  result->bounds_ = AABB{result->min(0), result->min(1), result->min(2), result->max(0), result->max(1), result->max(2)};
  return result;
}

} // namespace facile::core
