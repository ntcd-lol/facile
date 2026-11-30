#include "facile/world/fluid_shape.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {

namespace fs = facile::world::fluid_shape;
using facile::core::BlockPos;
using facile::core::VoxelShape;

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

bool check(bool ok, const char* what) {
  if (!ok) std::cerr << "fluid_shape_port_test failed: " << what << '\n';
  return ok;
}

bool box_is(const VoxelShape& shape, double height) {
  const auto bounds = shape.bounds();
  return bounds && near(bounds->min_x, 0.0) && near(bounds->min_y, 0.0) && near(bounds->min_z, 0.0) &&
         near(bounds->max_x, 1.0) && near(bounds->max_y, height) && near(bounds->max_z, 1.0);
}

enum class TestError { Missing };

struct TestWorld {
  using Error = TestError;

  int calls = 0;
  BlockPos queried{};
  fs::FluidKind above_kind = fs::FluidKind::Lava;
  bool fail = false;

  fs::Result<fs::FluidState, Error> fluid(const BlockPos& position) {
    ++calls;
    queried = position;
    if (fail) return fs::Result<fs::FluidState, Error>::err(Error::Missing);
    return fs::Result<fs::FluidState, Error>::ok(fs::FluidState::make(above_kind, 8, false));
  }
};

} // namespace

int main() {
  facile::world::FluidShapeCache cache;
  if (!check(cache.cached_states() == 0, "new cache is empty")) return 1;

  TestWorld world;
  const auto empty = cache.shape(world, fs::FluidState::empty(), BlockPos{1, 2, 3});
  if (!check(empty.is_ok() && empty.value().is_empty() && empty.value().is_empty_identity() &&
                 world.calls == 0 && cache.cached_states() == 0,
             "empty fluid yields the empty shape without a world query")) return 1;

  const auto water = fs::FluidState::water();
  const auto first = cache.shape(world, water, BlockPos{4, 5, 6});
  if (!check(first.is_ok() && box_is(first.value(), 0.8888888955116272) && world.calls == 1 &&
                 cache.cached_states() == 1,
             "source water height is f64(f32(8/9))")) return 1;

  world.above_kind = fs::FluidKind::FlowingWater; // Would make a fresh query full height.
  const auto cached = cache.shape(world, water, BlockPos{4, 5, 6});
  if (!check(cached.is_ok() && box_is(cached.value(), 0.8888888955116272) && world.calls == 1 &&
                 cache.cached_states() == 1,
             "first query's shape is cached for the kind/falling/amount key")) return 1;

  TestWorld falling_world;
  facile::world::FluidShapeCache falling_cache;
  const auto flowing = fs::FluidState::make(fs::FluidKind::FlowingWater, 3, false);
  const auto not_falling = falling_cache.shape(falling_world, flowing, BlockPos{0, 0, 0});
  falling_world.above_kind = fs::FluidKind::FlowingWater;
  const auto is_falling = falling_cache.shape(
      falling_world, fs::FluidState::make(fs::FluidKind::FlowingWater, 3, true), BlockPos{0, 0, 0});
  if (!check(not_falling.is_ok() && is_falling.is_ok() &&
                 box_is(not_falling.value(), 0.3333333432674408) && box_is(is_falling.value(), 1.0) &&
                 falling_cache.cached_states() == 2,
             "falling uses a separate cache slot and a full-height query")) return 1;

  TestWorld amount_world;
  facile::world::FluidShapeCache amount_cache;
  const auto one = amount_cache.shape(
      amount_world, fs::FluidState::make(fs::FluidKind::FlowingWater, 1, false), BlockPos{});
  const auto two = amount_cache.shape(
      amount_world, fs::FluidState::make(fs::FluidKind::FlowingWater, 2, false), BlockPos{});
  if (!check(one.is_ok() && two.is_ok() && box_is(one.value(), 0.1111111119389534) &&
                 box_is(two.value(), 0.2222222238779068) && amount_cache.cached_states() == 2,
             "amounts one and two have distinct heights and slots")) return 1;

  TestWorld kind_world;
  facile::world::FluidShapeCache kind_cache;
  const auto water_shape = kind_cache.shape(kind_world, water, BlockPos{});
  kind_world.above_kind = fs::FluidKind::Water; // Not the same family as lava.
  const auto lava_shape = kind_cache.shape(
      kind_world, fs::FluidState::make(fs::FluidKind::Lava, 8, false), BlockPos{});
  if (!check(water_shape.is_ok() && lava_shape.is_ok() &&
                 box_is(water_shape.value(), 0.8888888955116272) &&
                 box_is(lava_shape.value(), 0.8888888955116272) && kind_cache.cached_states() == 2,
             "lava and water at equal heights still take separate slots")) return 1;

  TestWorld error_world;
  error_world.fail = true;
  facile::world::FluidShapeCache error_cache;
  const auto failed = error_cache.shape(error_world, water, BlockPos{0, 0, 0});
  if (!check(failed.is_err() && failed.error() == TestError::Missing && error_world.calls == 1 &&
                 error_cache.cached_states() == 0,
             "a world error propagates and caches nothing")) return 1;

  TestWorld wrap_world;
  facile::world::FluidShapeCache wrap_cache;
  const auto wrapped = wrap_cache.shape(
      wrap_world, water, BlockPos{1, std::numeric_limits<std::int32_t>::max(), -2});
  const BlockPos expected_above{1, std::numeric_limits<std::int32_t>::min(), -2};
  if (!check(wrapped.is_ok() && wrap_world.queried == expected_above && wrap_world.calls == 1 &&
                 box_is(wrapped.value(), 0.8888888955116272),
             "the above-block query wraps INT32_MAX + 1 to INT32_MIN")) return 1;

  const auto normalized = fs::FluidState::make(fs::FluidKind::Empty, 7, true);
  if (!check(normalized.kind() == fs::FluidKind::Empty && normalized.amount() == 0 &&
                 !normalized.falling() && normalized.own_height() == 0.0f,
             "FluidState::new normalizes the empty fluid")) return 1;

  std::cout << "ok\n";
  return 0;
}
