#include "facile/core/random_ordered.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

using facile::core::OrderedDraws;
using facile::core::OrderedLegacyRandom;

namespace {

int fail(const char* what) {
  std::cerr << what << '\n';
  return 1;
}

struct Row {
  std::size_t item = 0;
  std::uint64_t state_before = 0;
  std::uint64_t state_after = 0;
  std::uint64_t value0 = 0;
  std::uint64_t value1 = 0;
};

int draws_on(std::size_t item) {
  switch (item % 5) {
    case 0: return 0;
    case 1: return 1;
    case 2: return 3;
    default: return static_cast<int>(item % 3);
  }
}

} // namespace

int main() {
  // An ungated random ignores the lane lifecycle; first int/state from Java's LCG.
  {
    OrderedLegacyRandom plain(42);
    plain.begin_item(3);
    plain.end_item();
    plain.finish_lane();
    if (plain.lane_done().has_value() || plain.next_int() != -1170105035 ||
        plain.state() != 0xba419d35d646ULL) {
      return fail("ungated lifecycle");
    }
  }

  // Reseeded lanes, mirroring ordered.rs: item k runs on lane k % 3.
  std::shared_ptr<OrderedDraws> shared;
  {
    OrderedLegacyRandom initial(42);
    initial.next_gaussian(); // Shared cache exists before the lanes start.
    shared = OrderedDraws::create(initial, 3);

    auto run = [&](std::size_t lane) -> std::vector<Row> {
      auto rng = shared->lane(lane);
      std::vector<Row> rows;
      for (std::size_t item = lane; item < 6; item += 3) {
        rng.begin_item(item);
        Row row{};
        row.item = item;
        switch (item) {
          case 0:
            rng.set_seed(11);
            rng.next_gaussian();
            break;
          case 1:
            rng.next_gaussian(); // Cached value: no state advance.
            row.state_before = rng.state();
            rng.set_seed(-7);
            rng.next_gaussian();
            break;
          case 2:
            rng.set_seed(std::numeric_limits<std::int64_t>::min());
            break;
          case 3:
            rng.next_gaussian();
            break;
          case 4:
            rng.next_gaussian();
            row.value0 = static_cast<std::uint64_t>(static_cast<std::int64_t>(rng.next_int()));
            break;
          case 5:
            row.value0 = static_cast<std::uint64_t>(static_cast<std::int64_t>(rng.next_int()));
            rng.set_seed(0);
            row.value1 = static_cast<std::uint64_t>(rng.next_long());
            rng.next_gaussian();
            break;
          default:
            break;
        }
        row.state_after = rng.state();
        rng.end_item();
        rows.push_back(row);
      }
      rng.finish_lane();
      return rows;
    };

    std::array<std::vector<Row>, 3> parts;
    std::vector<std::thread> threads;
    for (std::size_t lane = 0; lane < 3; ++lane) {
      threads.emplace_back([&, lane] { parts[lane] = run(lane); });
    }
    for (auto& thread : threads) thread.join();

    std::array<Row, 6> rows{};
    for (const auto& part : parts) {
      for (const auto& row : part) rows[row.item] = row;
    }

    const std::array<std::uint64_t, 6> expected_state = {
        0x36c92e87f3caULL, 0xf222edf76bd8ULL, 0x5deece66dULL,
        0x9b3970be8d41ULL, 0xa32dc9f68ab8ULL, 0x4f1df03a6063ULL};
    for (std::size_t i = 0; i < rows.size(); ++i) {
      if (rows[i].state_after != expected_state[i]) return fail("reseed item state");
    }
    if (rows[1].state_before != 0x36c92e87f3caULL ||
        rows[4].value0 != 0xffffffffa32dc9f6ULL ||
        rows[5].value0 != 1327362106ULL ||
        rows[5].value1 != 0xbb20b45fd4d95138ULL) {
      return fail("reseed item values");
    }

    auto final_rng = shared->finish();
    const auto state_before_cache = final_rng.state();
    final_rng.next_gaussian(); // The cached second value leaves the LCG state alone.
    if (state_before_cache != 0x4f1df03a6063ULL ||
        final_rng.state() != 0x4f1df03a6063ULL ||
        final_rng.next_long() != -8292973307042192125LL ||
        final_rng.state() != 0x1df425034d55ULL) {
      return fail("final stream");
    }
    shared->wait_past(2, 5);
  }

  // A lane that returns without finish_lane is marked done by LaneDone's destructor.
  {
    auto lane_shared = OrderedDraws::create(OrderedLegacyRandom(42), 2);
    std::thread panicking([&] {
      auto rng = lane_shared->lane(0);
      rng.begin_item(0);
      rng.set_seed(7);
      auto done = rng.lane_done();
      rng.next_gaussian();
      rng.end_item();
      (void)done;
    });

    auto rng = lane_shared->lane(1);
    rng.begin_item(1);
    rng.next_gaussian(); // Waits for lane 0, then consumes the cached value.
    const auto state = rng.state();
    rng.finish_lane();
    panicking.join();

    auto final_rng = lane_shared->finish();
    if (state != 0x2770b39700eULL ||
        final_rng.next_long() != 6425179856112732765LL ||
        final_rng.state() != 0x7d984a5d6878ULL) {
      return fail("lane done guard");
    }
  }

  // 40 items over three lanes: the same bounded draws as one serial stream.
  {
    auto bound_shared = OrderedDraws::create(OrderedLegacyRandom(42), 3);
    auto run = [&](std::size_t lane) -> std::vector<std::pair<std::size_t, std::vector<std::int32_t>>> {
      auto rng = bound_shared->lane(lane);
      std::vector<std::pair<std::size_t, std::vector<std::int32_t>>> out;
      for (std::size_t item = lane; item < 40; item += 3) {
        rng.begin_item(item);
        std::vector<std::int32_t> values;
        for (int i = 0; i < draws_on(item); ++i) values.push_back(rng.next_int_bound(1000));
        rng.end_item();
        out.emplace_back(item, std::move(values));
      }
      rng.finish_lane();
      return out;
    };

    std::array<std::vector<std::pair<std::size_t, std::vector<std::int32_t>>>, 3> parts;
    std::vector<std::thread> threads;
    for (std::size_t lane = 0; lane < 3; ++lane) {
      threads.emplace_back([&, lane] { parts[lane] = run(lane); });
    }
    for (auto& thread : threads) thread.join();

    std::array<std::vector<std::int32_t>, 40> by_item;
    for (const auto& part : parts) {
      for (const auto& entry : part) by_item[entry.first] = entry.second;
    }
    std::vector<std::int32_t> got;
    for (const auto& values : by_item) got.insert(got.end(), values.begin(), values.end());

    const std::vector<std::int32_t> expected = {
        130, 763, 248, 884, 970, 525, 505, 918, 519, 93, 182, 502, 276, 292, 476,
        32, 456, 170, 743, 209, 400, 863, 226, 913, 243, 241, 30, 458, 387, 246,
        730, 756, 430, 85, 217, 727, 212, 93, 713, 164, 379, 65, 823, 737, 975,
        534, 807};
    if (got != expected || bound_shared->finish().state() != 0xc0a47def475cULL) {
      return fail("bounded draws in list order");
    }
  }

  std::cout << "ok\n";
  return 0;
}
