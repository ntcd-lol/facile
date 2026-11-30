#include "facile/core/sweep.hpp"

#include <iostream>
#include <vector>

int main() {
  using namespace facile::core;

  const AABB box = AABB::unit_cube(Vec3::zero());

  std::vector<std::pair<BlockPos, std::int32_t>> visits;
  auto complete = sweep_intersected_blocks(Vec3::zero(), Vec3::zero(), box, 20,
                                           [&](BlockPos pos, std::int32_t step) {
                                             visits.emplace_back(pos, step);
                                             return true;
                                           });
  if (!complete.completed()) return 1;
  if (visits.size() != 8) return 2;
  for (const auto& [_, step] : visits) {
    if (step != 0) return 3;
  }

  auto stopped = sweep_intersected_blocks(Vec3::zero(), Vec3::zero(), box, 20,
                                          [](BlockPos, std::int32_t) { return false; });
  if (!stopped.stopped()) return 4;

  auto limited = sweep_intersected_blocks(Vec3::zero(), Vec3::zero(), box, 1,
                                          [](BlockPos, std::int32_t) { return true; });
  if (!limited.error || *limited.error != TraversalError::VisitLimit) return 5;

  auto nonfinite = sweep_intersected_blocks(Vec3::zero(), Vec3{std::numeric_limits<double>::infinity(), 0.0, 0.0},
                                            box, 20, [](BlockPos, std::int32_t) { return true; });
  if (!nonfinite.error || *nonfinite.error != TraversalError::NonFinite) return 6;

  std::cout << "ok\n";
  return 0;
}
