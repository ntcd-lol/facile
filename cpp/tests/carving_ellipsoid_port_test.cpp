#include "facile/core/carving_ellipsoid.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace {

bool check(bool condition, std::string_view what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << '\n';
    return false;
  }
  return true;
}

struct FailingOutput {
  using Error = int;
  int calls = 0;
  std::vector<std::array<std::int32_t, 3>> cells;

  [[nodiscard]] std::int32_t min_y() const { return 0; }
  [[nodiscard]] std::int32_t max_y() const { return 4; }
  std::optional<int> carve(std::int32_t x, std::int32_t y, std::int32_t z) {
    cells.push_back({x, y, z});
    return calls++ == 1 ? std::optional<int>{42} : std::nullopt;
  }
};

} // namespace

int main() {
  using namespace facile::core;

  // Reach uses f32 thickness, doubles for distance, and wrapping i32 steps.
  if (!check(can_reach({0, 0}, 8.0, 8.0, 0, 112, 0.0f) &&
                 can_reach({0, 0}, 26.0, 8.0, 0, 0, 0.0f) &&
                 !can_reach({0, 0}, 27.0, 8.0, 0, 0, 0.0f),
             "can_reach inside/boundary/outside")) {
    return 1;
  }
  if (!check(!can_reach({0, 0}, 1008.0, 8.0, std::numeric_limits<std::int32_t>::max(),
                        std::numeric_limits<std::int32_t>::min(), 0.0f),
             "can_reach wrapping step")) {
    return 1;
  }

  auto mask = CarvingMask::make(0, 4);
  std::vector<std::array<double, 3>> trace;
  std::vector<std::int32_t> visited_y;
  const auto carved = carve_ellipsoid(
      {0, 0}, {8.5, 2.5, 8.5}, 1.0, 1.0, *mask,
      [&](const std::array<double, 3>& normalized, std::int32_t by) {
        trace.push_back(normalized);
        visited_y.push_back(by);
        return false;
      });
  if (!check(carved.ok && !carved.error.has_value() && trace.size() == 4 &&
                 visited_y == std::vector<std::int32_t>{4, 3, 2, 1},
             "candidate order")) {
    return 1;
  }
  if (!check(trace[0] == std::array<double, 3>{0.0, 1.0, 0.0} &&
                 trace[1] == std::array<double, 3>{0.0, 0.0, 0.0} &&
                 trace[2] == std::array<double, 3>{0.0, -1.0, 0.0} &&
                 trace[3] == std::array<double, 3>{0.0, -2.0, 0.0},
             "normalized coordinates")) {
    return 1;
  }
  if (!check(mask->contains(8, 4, 8) && mask->contains(8, 3, 8) && mask->contains(8, 2, 8) &&
                 mask->contains(8, 1, 8) && !mask->contains(8, 0, 8) && !mask->contains(7, 3, 8) &&
                 !mask->contains(8, 3, 7),
             "carved cells")) {
    return 1;
  }

  auto skipped_mask = CarvingMask::make(0, 4);
  const auto skipped = carve_ellipsoid(
      {0, 0}, {8.5, 2.5, 8.5}, 1.0, 1.0, *skipped_mask,
      [](const std::array<double, 3>& n, std::int32_t) {
        return n[0] * n[0] + n[1] * n[1] + n[2] * n[2] >= 1.0;
      });
  if (!check(skipped.ok && skipped_mask->contains(8, 3, 8) && !skipped_mask->contains(8, 4, 8) &&
                 !skipped_mask->contains(8, 2, 8),
             "skip predicate")) {
    return 1;
  }

  auto far_mask = CarvingMask::make(0, 4);
  int far_calls = 0;
  const auto far = carve_ellipsoid(
      {0, 0}, {100.5, 2.5, 8.5}, 1.0, 1.0, *far_mask,
      [&](const std::array<double, 3>&, std::int32_t) {
        ++far_calls;
        return false;
      });
  if (!check(far.ok && far_calls == 0 && far_mask->is_empty(), "out-of-reach early exit")) {
    return 1;
  }

  auto budget_mask = CarvingMask::make(0, 4);
  std::size_t short_budget = 3;
  const auto exhausted = carve_ellipsoid_with_budget(
      {0, 0}, {8.5, 2.5, 8.5}, 1.0, 1.0, *budget_mask,
      [](const std::array<double, 3>&, std::int32_t) { return false; }, short_budget);
  // Three candidates were paid for and carved; the fourth hit the exhausted budget.
  const bool partial_writes = budget_mask->contains(8, 4, 8) && budget_mask->contains(8, 3, 8) &&
                              budget_mask->contains(8, 2, 8) && !budget_mask->contains(8, 1, 8);
  auto exact_mask = CarvingMask::make(0, 4);
  std::size_t exact_budget = 4;
  const auto exact = carve_ellipsoid_with_budget(
      {0, 0}, {8.5, 2.5, 8.5}, 1.0, 1.0, *exact_mask,
      [](const std::array<double, 3>&, std::int32_t) { return false; }, exact_budget);
  if (!check(!exhausted.ok && exhausted.error && exhausted.error->is_iteration_limit() &&
                 short_budget == 0 && partial_writes && exact.ok && exact_budget == 0 &&
                 exact_mask->contains(8, 1, 8),
             "shared candidate budget")) {
    return 1;
  }

  FailingOutput failing;
  const auto failed = carve_ellipsoid(
      {0, 0}, {8.5, 2.5, 8.5}, 1.0, 1.0, failing,
      [](const std::array<double, 3>&, std::int32_t) { return false; });
  if (!check(!failed.ok && failed.error && !failed.error->is_iteration_limit() &&
                 failed.error->output_error() && *failed.error->output_error() == 42 &&
                 failing.cells.size() == 2 && failing.cells[0] == std::array<std::int32_t, 3>{8, 4, 8} &&
                 failing.cells[1] == std::array<std::int32_t, 3>{8, 3, 8},
             "output error retains earlier writes")) {
    return 1;
  }

  auto small_mask = CarvingMask::make(0, 15);
  const auto bad_index = small_mask ? small_mask->carve(0, -1, 0) : std::nullopt;
  if (!check(!CarvingMask::make(5, 4).has_value() && !CarvingMask::make(0, 5000).has_value() &&
                 CarvingMask::make(-64, 319).has_value() && bad_index.has_value() &&
                 carving_mask_error_message(*bad_index) == "carving mask index is negative",
             "mask bounds and error")) {
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
