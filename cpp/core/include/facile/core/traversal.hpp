#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "facile/core/block_box_iter.hpp"
#include "facile/core/jmath.hpp"
#include "facile/core/vec3.hpp"

namespace facile::core {

enum class TraversalError { NonFinite, VisitLimit, InvalidBounds };

// Result akin to Rust Result<Option<T>, TraversalError>.
template <class T>
struct TraversalResult {
  std::optional<T> value;        // hit result (if visitor returned)
  bool miss = true;              // no hit / exhausted
  std::optional<TraversalError> error;
  [[nodiscard]] bool has_value() const { return value.has_value(); }
};

// Ordered block visits for a finite ray, ported from horizon-core geometry::traverse_blocks.
template <class T, class Visitor>
std::optional<T> traverse_blocks(const Vec3& start, const Vec3& end, std::size_t max_visits, Visitor&& visitor, TraversalError* err = nullptr) {
  if (!start.is_finite() || !end.is_finite()) { if (err) *err = TraversalError::NonFinite; throw std::invalid_argument("non-finite"); }
  // Need to return error type; simpler throw, but provide err out. We'll use optional + err.
  if (start == end) return std::nullopt;
  const Vec3 finish = end.lerp(start, -1e-7);
  const Vec3 origin = start.lerp(end, -1e-7);
  const Vec3 delta_v = origin.vector_to(finish);
  const double delta[3] = {delta_v.x, delta_v.y, delta_v.z};
  if (!origin.is_finite() || !finish.is_finite() || !std::isfinite(delta[0]) || !std::isfinite(delta[1]) || !std::isfinite(delta[2])) {
    if (err) *err = TraversalError::NonFinite; throw std::invalid_argument("non-finite");
  }
  const double orig[3] = {origin.x, origin.y, origin.z};
  std::int32_t position[3] = {jmath::floor_i32(orig[0]), jmath::floor_i32(orig[1]), jmath::floor_i32(orig[2])};
  int sign[3];
  for (int i = 0; i < 3; ++i) sign[i] = delta[i] == 0.0 ? 0 : (delta[i] > 0 ? 1 : -1);
  double step[3];
  for (int i = 0; i < 3; ++i) step[i] = sign[i] == 0 ? std::numeric_limits<double>::max() : sign[i] / delta[i];
  double boundary[3];
  for (int i = 0; i < 3; ++i) {
    const double value = orig[i];
    const double fraction = value - static_cast<double>(static_cast<std::int64_t>(std::floor(value)));
    boundary[i] = step[i] * (sign[i] > 0 ? 1.0 - fraction : fraction);
  }
  std::size_t visited = 0;
  while (true) {
    if (visited == max_visits) { if (err) *err = TraversalError::VisitLimit; throw std::invalid_argument("visit limit"); }
    ++visited;
    if (auto result = visitor(BlockPos{position[0], position[1], position[2]})) return result;
    if (!(boundary[0] <= 1.0 || boundary[1] <= 1.0 || boundary[2] <= 1.0)) return std::nullopt;
    int axis;
    if (boundary[0] < boundary[1]) axis = boundary[0] < boundary[2] ? 0 : 2;
    else axis = boundary[1] < boundary[2] ? 1 : 2;
    position[axis] = static_cast<std::int32_t>(static_cast<std::uint32_t>(position[axis]) + static_cast<std::uint32_t>(sign[axis]));
    boundary[axis] += step[axis];
  }
}

// Result-returning variant matching Rust `traverse_blocks -> Result<Option<T>, TraversalError>`.
template <class T, class Visitor>
TraversalResult<T> traverse_blocks_result(const Vec3& start, const Vec3& end, std::size_t max_visits, Visitor&& visitor) {
  try {
    auto v = traverse_blocks<T>(start, end, max_visits, std::forward<Visitor>(visitor));
    TraversalResult<T> r; r.value = v; r.miss = !v.has_value(); r.error = std::nullopt; return r;
  } catch (const std::invalid_argument& e) {
    TraversalResult<T> r; r.miss = true;
    r.error = std::string(e.what()).find("visit limit") != std::string::npos ? TraversalError::VisitLimit : TraversalError::NonFinite;
    return r;
  }
}

} // namespace facile::core
