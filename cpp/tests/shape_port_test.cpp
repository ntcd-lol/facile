#include "facile/core/movement.hpp"
#include "facile/core/shape.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

using namespace facile::core;

namespace {

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

bool vec_near(const Vec3& a, const Vec3& b, double eps = 1.0e-9) {
  return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}

bool boxes_equal(const std::vector<AABB>& a, const std::vector<AABB>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!near(a[i].min_x, b[i].min_x) || !near(a[i].min_y, b[i].min_y) || !near(a[i].min_z, b[i].min_z) ||
        !near(a[i].max_x, b[i].max_x) || !near(a[i].max_y, b[i].max_y) || !near(a[i].max_z, b[i].max_z)) {
      return false;
    }
  }
  return true;
}

VoxelShape unwrap(ShapeResult<VoxelShape> result) {
  if (!result.is_ok()) {
    std::cerr << "shape result error\n";
    std::abort();
  }
  return *result.value;
}

bool test_collision_and_clip() {
  const VoxelShape shape = unwrap(VoxelShape::from_cube({1, 1, 1}, std::vector<bool>{true}));
  const AABB player{-0.6, 0.0, 0.2, -0.2, 1.8, 0.8};
  if (!near(shape.collide(0, player, 1.0), 0.2)) return false;
  if (!near(shape.collide(2, player, 1.0), 1.0)) return false;
  if (shape.boxes().size() != 1) return false;
  const auto hit = shape.clip(Vec3{0.5, 0.5, 0.5}, Vec3{2.0, 0.5, 0.5}, BlockPos{});
  if (!hit || !hit->inside) return false;
  const VoxelShape empty = VoxelShape::empty();
  const double negative_zero = -0.0;
  if (std::bit_cast<std::uint64_t>(empty.collide(0, player, negative_zero)) !=
      std::bit_cast<std::uint64_t>(negative_zero)) {
    return false;
  }
  return true;
}

bool test_sparse_stair_and_closest_point() {
  const VoxelShape stair = unwrap(VoxelShape::from_cube(
      {2, 2, 2}, std::vector<bool>{true, true, false, false, true, true, true, true}));
  if (stair.boxes().size() != 2) return false;
  const auto point = stair.closest_point(Vec3{0.1, 0.9, 0.5});
  if (!point || !vec_near(*point, Vec3{0.1, 0.5, 0.5})) return false;
  if (VoxelShape::from_mixed_grid({std::vector<double>{0.0, 1.0}, std::vector<double>{0.0, 1.0},
                                   std::vector<double>{0.0, 1.0}},
                                  std::vector<bool>{}, {false, false, false})
          .is_ok()) {
    return false;
  }
  return true;
}

bool test_moved_boxes_match_rebuilt_grid() {
  const VoxelShape stair = unwrap(VoxelShape::from_cube(
      {2, 2, 2}, std::vector<bool>{true, true, false, false, true, true, true, true}));
  const VoxelShape slab = unwrap(VoxelShape::from_grid({std::vector<double>{0.0, 1.0},
                                                       std::vector<double>{0.0, 0.5},
                                                       std::vector<double>{0.0, 1.0}},
                                                      std::vector<bool>{true}));
  const std::vector<Vec3> offsets{{3.0, -64.0, -7.0},
                                  {-0.0, 0.0, -0.0},
                                  {1.0e-9, 319.999, -30'000'000.0},
                                  {static_cast<double>(std::numeric_limits<std::int32_t>::max()),
                                   static_cast<double>(std::numeric_limits<std::int32_t>::min()), 0.1}};
  for (const VoxelShape* shape : {&VoxelShape::block_ref(), &stair, &slab}) {
    for (const Vec3& offset : offsets) {
      const VoxelShape moved = shape->moved(offset);
      const auto sizes = shape->sizes();
      std::vector<bool> occupied(sizes[0] * sizes[1] * sizes[2], false);
      for (std::size_t i = 0; i < occupied.size(); ++i) {
        const auto x = static_cast<std::int32_t>(i / (sizes[1] * sizes[2]));
        const auto y = static_cast<std::int32_t>(i / sizes[2] % sizes[1]);
        const auto z = static_cast<std::int32_t>(i % sizes[2]);
        occupied[i] = shape->is_full(x, y, z);
      }
      std::array<std::vector<double>, 3> coords;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        const auto span = moved.coordinates(axis);
        coords[axis].assign(span.begin(), span.end());
      }
      const VoxelShape rebuilt = unwrap(VoxelShape::from_grid(coords, occupied));
      const std::vector<AABB> moved_boxes(moved.boxes().begin(), moved.boxes().end());
      const std::vector<AABB> rebuilt_boxes(rebuilt.boxes().begin(), rebuilt.boxes().end());
      if (!boxes_equal(moved_boxes, rebuilt_boxes)) return false;
      if (moved.bounds().has_value() != rebuilt.bounds().has_value()) return false;
      if (moved.bounds() && !vec_near(moved.bounds()->min_position(), rebuilt.bounds()->min_position())) return false;
      if (moved.bounds() && !vec_near(moved.bounds()->max_position(), rebuilt.bounds()->max_position())) return false;
    }
  }
  if (!VoxelShape::block().is_block()) return false;
  if (VoxelShape::block().moved(Vec3::zero()).is_block()) return false;
  if (VoxelShape::block().fresh_identity().is_block()) return false;
  return true;
}

bool test_each_axis_keeps_its_own_offset() {
  const std::array<std::vector<double>, 3> coords{std::vector<double>{0.0, 0.25, 1.0},
                                                  std::vector<double>{0.0, 0.5},
                                                  std::vector<double>{0.0, 0.125, 0.75, 1.0}};
  const VoxelShape shape = unwrap(VoxelShape::from_grid(coords, std::vector<bool>(6, true)));
  const Vec3 offset{3.0, -64.0, 0.1};
  const VoxelShape moved = shape.moved(offset);
  const double expected_offsets[3] = {3.0, -64.0, 0.1};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const auto got = moved.coordinates(axis);
    if (got.size() != coords[axis].size()) return false;
    for (std::size_t i = 0; i < got.size(); ++i) {
      if (std::bit_cast<std::uint64_t>(got[i]) !=
          std::bit_cast<std::uint64_t>(coords[axis][i] + expected_offsets[axis])) {
        return false;
      }
      if (std::bit_cast<std::uint64_t>(shape.coordinates(axis)[i]) !=
          std::bit_cast<std::uint64_t>(coords[axis][i])) {
        return false;
      }
    }
  }
  return true;
}

bool test_from_box_quantization() {
  const VoxelShape full = unwrap(VoxelShape::from_box(AABB::unit_cube(Vec3::zero())));
  if (!full.same_identity(VoxelShape::block())) return false;
  const VoxelShape slab = unwrap(VoxelShape::from_box(AABB{0, 0, 0, 1, 0.5, 1}));
  if (!slab.is_cube()) return false;
  if (slab.sizes() != std::array<std::size_t, 3>{1, 2, 1}) return false;
  if (!near(slab.max(1), 0.5)) return false;
  const VoxelShape thin = unwrap(VoxelShape::from_box(AABB{0, 0, 0, 1e-8, 1, 1}));
  if (!thin.same_identity(VoxelShape::empty())) return false;
  const double just_below_half = std::bit_cast<double>(std::bit_cast<std::uint64_t>(0.5) - 1);
  if (round_small(just_below_half) != 0) return false;
  return true;
}

bool test_join_optimization() {
  const VoxelShape a = unwrap(VoxelShape::from_box(AABB{0, 0, 0, 1, 0.5, 1}));
  const VoxelShape b = unwrap(VoxelShape::from_box(AABB{0.5, 0.5, 0, 1, 1, 1}));
  const VoxelShape combined = unwrap(a.join(b, ShapeOp::kOr()));
  if (combined.boxes().size() != 2) return false;
  if (!near(combined.max(1), 1.0)) return false;
  const VoxelShape unoptimized = unwrap(a.join_unoptimized(b, ShapeOp::kOr()));
  const auto difference = combined.join_is_not_empty(unoptimized, ShapeOp::kXor());
  if (!difference.is_ok() || *difference.value) return false;
  return true;
}

bool test_quantized_empty_extrema() {
  const VoxelShape shape = unwrap(VoxelShape::from_box(AABB{1e-8, 0.875, -1e-8, 0.12500001, 1.0, 9e-8}));
  if (!shape.is_empty()) return false;
  if (!near(shape.min(1), 0.875) || !near(shape.max(1), 1.0)) return false;
  if (shape.max(2) != -std::numeric_limits<double>::infinity()) return false;
  if (!near(block_floor_height(VoxelShape::empty(), [&]() -> const VoxelShape& { return shape; }), 0.0)) return false;
  if (!shape.optimized()->same_identity(VoxelShape::empty())) return false;
  return true;
}

bool test_face_cache() {
  const auto make_shape = [] {
    return unwrap(VoxelShape::from_cube(
        {2, 2, 2}, std::vector<bool>{true, false, false, false, false, false, false, false}));
  };

  const VoxelShape shape = make_shape();
  for (const auto& entry : shape.identity->faces) {
    if (entry) return false;
  }
  const VoxelShape face = unwrap(shape.face_shape(Direction::Down));
  if (face.same_identity(shape)) return false;
  const VoxelShape cloned = shape;
  if (!face.same_identity(unwrap(cloned.face_shape(Direction::Down)))) return false;
  const VoxelShape fresh = shape.fresh_identity();
  for (const auto& entry : fresh.identity->faces) {
    if (entry) return false;
  }
  const VoxelShape zero_moved = shape.moved(Vec3::zero());
  for (const auto& entry : zero_moved.identity->faces) {
    if (entry) return false;
  }
  if (face.is_empty()) return false;

  const VoxelShape transient_shape = make_shape();
  for (const Direction direction : kDirectionAll) {
    const std::size_t i = static_cast<std::size_t>(direction);
    const VoxelShape transient = unwrap(transient_shape.face_shape_transient(direction));
    if (transient_shape.identity->faces[i]) return false;
    const VoxelShape cached = unwrap(transient_shape.face_shape(direction));
    if (!transient_shape.identity->faces[i]) return false;
    const std::vector<AABB> transient_boxes(transient.boxes().begin(), transient.boxes().end());
    const std::vector<AABB> cached_boxes(cached.boxes().begin(), cached.boxes().end());
    if (!boxes_equal(transient_boxes, cached_boxes)) return false;
    if (!unwrap(transient_shape.face_shape_transient(direction)).same_identity(cached)) return false;
  }
  return true;
}

bool test_join_details() {
  const VoxelShape a = unwrap(VoxelShape::from_grid({std::vector<double>{0.0, 1.0}, std::vector<double>{0.0, 1.0},
                                                     std::vector<double>{0.0, 1.0}},
                                                    std::vector<bool>{true}));
  const VoxelShape b = unwrap(VoxelShape::from_grid({std::vector<double>{-0.0, 1.0}, std::vector<double>{0.0, 1.0},
                                                     std::vector<double>{0.0, 1.0}},
                                                    std::vector<bool>{true}));
  const VoxelShape joined = unwrap(a.join_unoptimized(b, ShapeOp::kFalse()));
  if (!joined.is_empty()) return false;
  if (std::bit_cast<std::uint64_t>(joined.coordinates(0)[0]) != std::bit_cast<std::uint64_t>(0.0)) return false;
  if (joined.coordinates(0).size() != 2) return false;

  const VoxelShape moved = VoxelShape::block().moved(Vec3{2.0, 0.0, 0.0});
  const VoxelShape alias = unwrap(VoxelShape::empty().join_unoptimized(moved, ShapeOp::kOr()));
  if (!moved.same_identity(alias)) return false;
  const VoxelShape result = unwrap(moved.join_unoptimized(alias, ShapeOp::kFalse()));
  if (!result.same_identity(VoxelShape::empty())) return false;
  if (result.coordinates(0).size() != 1 || result.coordinates(0)[0] != 0.0) return false;
  if (moved.same_identity(moved.moved(Vec3::zero()))) return false;

  const VoxelShape block = VoxelShape::block();
  const VoxelShape shifted = block.moved(Vec3{0.5, 0.0, 0.0});
  if (!near(unwrap(block.join_unoptimized(shifted, ShapeOp::kOr())).max(0), 1.5)) return false;
  const VoxelShape intersection = unwrap(block.join_unoptimized(shifted, ShapeOp::kAnd()));
  if (!near(intersection.min(0), 0.5) || !near(intersection.max(0), 1.0)) return false;
  const VoxelShape difference = unwrap(block.join_unoptimized(shifted, ShapeOp::kOnlyFirst()));
  if (!near(difference.max(0), 0.5)) return false;
  const auto xor_result = block.join_is_not_empty(block, ShapeOp::kXor());
  if (!xor_result.is_ok() || *xor_result.value) return false;
  if (!block.join_unoptimized(shifted, ShapeOp::from_truth_table(1)).is_err()) return false;
  return true;
}

bool test_movement() {
  const VoxelShape wall = VoxelShape::block();
  const AABB bounds{-0.6, 0.0, 0.2, -0.2, 1.8, 0.8};
  const auto wall_ptrs = shape_ptrs({&wall});
  if (!vec_near(resolve_shape_movement(Vec3{1.0, 0.0, 0.1}, bounds, wall_ptrs), Vec3{0.2, 0.0, 0.1})) return false;
  const Vec3 negative_zero{-0.0, -0.0, -0.0};
  if (std::bit_cast<std::uint64_t>(resolve_shape_movement(negative_zero, bounds, {}).x) !=
      std::bit_cast<std::uint64_t>(negative_zero.x)) {
    return false;
  }
  if (!vec_near(resolve_shape_movement(negative_zero, bounds, wall_ptrs), Vec3::zero())) return false;

  const VoxelShape stair = unwrap(VoxelShape::from_cube({1, 2, 1}, std::vector<bool>{true, true}));
  const auto stair_ptrs = shape_ptrs({&stair, &stair});
  auto heights = candidate_step_heights(AABB::block(0, 0, 0), stair_ptrs, 0.6f, 0.0f);
  if (heights.size() != 1 || !near(heights[0], 0.5f)) return false;
  heights = candidate_step_heights(AABB::block(0, 0, 0), shape_ptrs({&stair}), 1.0f, 0.5f);
  if (heights.size() != 2 || !near(heights[0], 0.0f) || !near(heights[1], 1.0f)) return false;

  const VoxelShape ledge = unwrap(VoxelShape::from_box(AABB{0, 0, 0, 1, 0.5, 1}));
  const auto ledge_ptrs = shape_ptrs({&ledge});
  std::vector<AABB> queries;
  const Vec3 requested{1.0, 0.0, 0.0};
  const Vec3 stepped = resolve_step_movement(requested, bounds, 0.6f, true,
                                             [&](const AABB& query) {
                                               queries.push_back(query);
                                               return ledge_ptrs;
                                             });
  if (!vec_near(stepped, Vec3{1.0, 0.5, 0.0})) return false;
  if (queries.size() != 2) return false;
  if (!vec_near(queries[0].min_position(), bounds.expand_towards(requested).min_position())) return false;
  if (!near(queries[1].min(1), -static_cast<double>(1.0e-5f))) return false;
  if (!vec_near(resolve_step_movement(requested, bounds, 0.6f, false,
                                      [&](const AABB&) { return ledge_ptrs; }),
                Vec3{0.2, 0.0, 0.0})) {
    return false;
  }

  const Vec3 tiny{-0.0, 1e-200, -0.0};
  const Vec3 unchanged = resolve_step_movement(tiny, AABB::block(0, 0, 0), 0.6f, true,
                                               [](const AABB&) -> std::vector<const VoxelShape*> {
                                                 std::abort();
                                               });
  if (std::bit_cast<std::uint64_t>(unchanged.x) != std::bit_cast<std::uint64_t>(-0.0)) return false;
  if (std::bit_cast<std::uint64_t>(unchanged.z) != std::bit_cast<std::uint64_t>(-0.0)) return false;

  if (!near(block_floor_height(wall, []() -> const VoxelShape& { std::abort(); }), 1.0)) return false;
  if (!near(block_floor_height(VoxelShape::empty(), [&]() -> const VoxelShape& { return wall; }), 0.0)) return false;
  if (block_floor_height(VoxelShape::empty(), []() -> const VoxelShape& { return VoxelShape::empty_ref(); }) !=
      -std::numeric_limits<double>::infinity()) {
    return false;
  }

  for (int fail = 0; fail < 2; ++fail) {
    int queries_count = 0;
    const auto result = try_resolve_step_movement<int>(
        Vec3{1.0, 0.0, 0.0}, bounds, 0.6f, true, [&](const AABB&) {
          const int call = queries_count++;
          if (call == fail) return ShapeCollectionResult<int>{{}, call};
          return ShapeCollectionResult<int>{ledge_ptrs, std::nullopt};
        });
    if (result.ok() || !result.error || *result.error != fail) return false;
    if (queries_count != fail + 1) return false;
  }
  const auto zero_movement = try_resolve_step_movement<int>(
      Vec3{-0.0, -0.0, -0.0}, bounds, 0.6f, true, [](const AABB&) -> ShapeCollectionResult<int> {
        std::abort();
      });
  if (!zero_movement.ok()) return false;
  if (std::bit_cast<std::uint64_t>(zero_movement.value->x) != std::bit_cast<std::uint64_t>(-0.0)) return false;
  return true;
}

} // namespace

int main() {
  if (!test_collision_and_clip()) return 1;
  if (!test_sparse_stair_and_closest_point()) return 2;
  if (!test_moved_boxes_match_rebuilt_grid()) return 3;
  if (!test_each_axis_keeps_its_own_offset()) return 4;
  if (!test_from_box_quantization()) return 5;
  if (!test_join_optimization()) return 6;
  if (!test_quantized_empty_extrema()) return 7;
  if (!test_face_cache()) return 8;
  if (!test_join_details()) return 9;
  if (!test_movement()) return 10;
  std::cout << "ok\n";
  return 0;
}
