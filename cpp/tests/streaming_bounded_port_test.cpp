#include "facile/client/streaming_bounded.hpp"

#include <cstdint>
#include <iostream>
#include <tuple>
#include <vector>

int main() {
  using facile::client::streaming::nearest_first;
  using Entry = std::tuple<std::int64_t, std::int32_t, std::int32_t, std::uint32_t>;

  // The light and mesh stages submit bounded work, the nearest first: what
  // exceeds the room stays dirty, to be chosen again - from the current centre
  // - as capacity frees. Submitted whole, the queue once held every ready
  // column's jobs and grew with the render distance (#3629); ties break by
  // position, so the choice is deterministic.
  std::vector<Entry> candidates;
  candidates.reserve(40);
  for (std::int32_t i = 0; i < 40; ++i) {
    const std::int32_t x = i / 8 - 2;
    const std::int32_t z = i % 8 - 3;
    const std::int64_t dist =
        static_cast<std::int64_t>((x - 3) * (x - 3) + (z - 2) * (z - 2));
    const std::uint32_t mask = static_cast<std::uint32_t>(1u) << (i % 24);
    candidates.emplace_back(dist, x, z, mask);
  }

  std::vector<Entry> expected = candidates;
  std::sort(expected.begin(), expected.end());

  std::vector<Entry> none = candidates;
  nearest_first(none, 0);
  if (!none.empty()) {
    std::cerr << "room 0 should be empty\n";
    return 1;
  }

  std::vector<Entry> nearest = candidates;
  nearest_first(nearest, 5);
  if (nearest.size() != 5) {
    std::cerr << "room 5 size\n";
    return 1;
  }
  std::vector<Entry> expected_first5(expected.begin(), expected.begin() + 5);
  if (nearest != expected_first5) {
    std::cerr << "room 5 contents\n";
    return 1;
  }

  std::vector<Entry> past = expected;
  nearest_first(past, expected.size() + 10);
  if (past != expected) {
    std::cerr << "oversized room should keep all sorted\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
