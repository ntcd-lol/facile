#include "facile/core/geometry_border.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace facile::core;

namespace {

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

bool bounds_equal(const std::array<double, 4>& actual, const std::array<double, 4>& expected) {
  for (std::size_t i = 0; i < 4; ++i) {
    if (!near(actual[i], expected[i])) return false;
  }
  return true;
}

bool check(bool condition, const char* label) {
  if (!condition) std::cerr << "geometry_border_port_test: " << label << '\n';
  return condition;
}

}  // namespace

int main() {
  // 1. Static extents: [minX, minZ, maxX, maxZ] centered at (1, 2), size 10.
  {
    const auto border = BorderGeometry::create({1.0, 2.0}, 10.0, 100);
    if (!check(border.is_ok() && bounds_equal(border->bounds(0.0F), {-4.0, -3.0, 6.0, 7.0}) &&
                   border->center() == std::array<double, 2>{1.0, 2.0} && border->absolute_max() == 100 &&
                   near(border->size(), 10.0) && border->status() == BorderStatus::Stationary &&
                   border->lerp_time() == 0 && near(border->lerp_speed(), 0.0),
               "static extent")) {
      return 1;
    }
  }

  // 2. Bounds clamp independently on both axes, including the absolute limit.
  {
    const auto border = BorderGeometry::create({100.0, -100.0}, 500.0, 64);
    if (!check(border.is_ok() && bounds_equal(border->bounds(0.0F), {-64.0, -64.0, 64.0, 64.0}),
               "clamped bounds")) {
      return 1;
    }
  }

  // 3. Distance uses [minX, minZ, maxX, maxZ]; max_x is exclusive at margin 0.
  {
    const auto border = BorderGeometry::create({1.0, 2.0}, 10.0, 100);
    if (!check(border.is_ok() && near(border->distance_to_border(0.0, 0.0), 3.0) &&
                   near(border->distance_to_border(6.0, 7.0), 0.0) &&
                   !border->is_within_bounds(6.0, 2.0, 0.0) && border->is_within_bounds(6.0, 2.0, 0.5),
               "distance and within bounds")) {
      return 1;
    }
  }

  // 4. Invalid parameters leave the existing extent untouched (ported Rust test).
  {
    auto border = BorderGeometry::create({1.0, 2.0}, 10.0, 100);
    const auto before = border.is_ok() ? border->bounds(0.0F) : std::array<double, 4>{};
    const bool rejected = border.is_err() ||
                          (border->set_center({std::numeric_limits<double>::quiet_NaN(), 0.0}).is_err() &&
                           border->set_size(-1.0).is_err() &&
                           border->set_size(std::numeric_limits<double>::infinity()).is_err() &&
                           border->set_absolute_max(-1).is_err() &&
                           border->lerp_size_between(10.0, 20.0, -1).is_err() &&
                           border->lerp_size_between(10.0, std::numeric_limits<double>::quiet_NaN(), 1).is_err());
    if (!check(rejected && border.is_ok() && bounds_equal(border->bounds(0.0F), before) &&
                   border->center() == std::array<double, 2>{1.0, 2.0} && near(border->size(), 10.0) &&
                   border->status() == BorderStatus::Stationary,
               "invalid parameters unchanged")) {
      return 1;
    }
  }

  // 5. Growing 10 -> 20 over four ticks starts at `from`, not the target.
  auto growing = BorderGeometry::create({0.0, 0.0}, 10.0, 1000);
  if (!check(growing.is_ok() && growing->lerp_size_between(10.0, 20.0, 4).is_ok() &&
                 near(growing->size(), 10.0) && near(growing->lerp_target(), 20.0) &&
                 growing->lerp_time() == 4 && near(growing->lerp_speed(), 2.5) &&
                 growing->status() == BorderStatus::Growing &&
                 bounds_equal(growing->bounds(0.0F), {-5.0, -5.0, 5.0, 5.0}),
             "growing initial")) {
    return 1;
  }

  // 6. After one tick, collision bounds use the previous size; partial_tick=1
  // interpolates to 12.5, giving a half-size of 6.25.
  if (!check(growing->tick().is_ok() && near(growing->size(), 12.5) && growing->lerp_time() == 3 &&
                 bounds_equal(growing->bounds(0.0F), {-5.0, -5.0, 5.0, 5.0}) &&
                 bounds_equal(growing->bounds(1.0F), {-6.25, -6.25, 6.25, 6.25}),
             "growing after tick")) {
    return 1;
  }

  // 7. Four more ticks finish the interpolation and install a stationary extent.
  if (!check(growing->tick().is_ok() && growing->tick().is_ok() && growing->tick().is_ok() &&
                 growing->tick().is_ok() && near(growing->size(), 20.0) &&
                 growing->status() == BorderStatus::Stationary && growing->lerp_time() == 0 &&
                 near(growing->lerp_speed(), 0.0) &&
                 bounds_equal(growing->bounds(0.0F), {-10.0, -10.0, 10.0, 10.0}),
             "growing finished")) {
    return 1;
  }

  // 8. Shrinking 100 -> 0 over two ticks; speed is the absolute delta over duration.
  {
    auto shrinking = BorderGeometry::create({0.0, 0.0}, 100.0, 1000);
    if (!check(shrinking.is_ok() && shrinking->lerp_size_between(100.0, 0.0, 2).is_ok() &&
                   shrinking->status() == BorderStatus::Shrinking && near(shrinking->lerp_speed(), 50.0) &&
                   shrinking->tick().is_ok() && near(shrinking->size(), 50.0) && shrinking->tick().is_ok() &&
                   near(shrinking->size(), 0.0) &&
                   bounds_equal(shrinking->bounds(0.0F), {0.0, 0.0, 0.0, 0.0}),
               "shrinking")) {
      return 1;
    }
  }

  // 9. Zero duration is accepted: 0/0 falls through to the target, speed is +inf.
  {
    auto instant = BorderGeometry::create({0.0, 0.0}, 10.0, 100);
    if (!check(instant.is_ok() && instant->lerp_size_between(10.0, 20.0, 0).is_ok() &&
                   near(instant->size(), 20.0) && instant->lerp_time() == 0 &&
                   std::isinf(instant->lerp_speed()) && instant->status() == BorderStatus::Growing &&
                   instant->tick().is_ok() && near(instant->size(), 20.0) &&
                   instant->status() == BorderStatus::Stationary,
               "zero duration")) {
      return 1;
    }
  }

  // 10. The collision shape is the infinite region outside the rounded inside box.
  {
    const auto border = BorderGeometry::create({1.0, 2.0}, 10.0, 100);
    const auto shape = border.is_ok() ? border->collision_shape() : ShapeResult<VoxelShape>{};
    const auto box = shape.is_ok() ? shape->bounds() : std::optional<AABB>{};
    const double infinity = std::numeric_limits<double>::infinity();
    if (!check(shape.is_ok() && box.has_value() && box->min_x == -infinity && box->max_x == infinity &&
                   !shape->is_empty(),
               "collision shape")) {
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
