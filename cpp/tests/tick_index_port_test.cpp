#include "facile/core/tick_index.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

int main() {
  using facile::core::DeadlineIndex;

  DeadlineIndex index;
  if (index.capacity() != 32 || index.size() != 0 || !index.empty()) {
    std::cerr << "default state\n";
    return 1;
  }
  if (index.find(1) != 17 || index.find(2) != 2 || index.find(3) != 10) {
    std::cerr << "home slots\n";
    return 1;
  }

  index.put(0, 100);
  index.put(1, 10);
  index.put(2, 20);
  if (index.size() != 3 || index.get(0) != 100 || index.get(1) != 10 || index.get(2) != 20) {
    std::cerr << "put/get\n";
    return 1;
  }

  std::vector<std::int64_t> order;
  index.visit([&](std::int64_t key, std::int64_t&) {
    order.push_back(key);
    return false;
  });
  if (order != std::vector<std::int64_t>{0, 1, 2}) { // zero slot first, then descending slots
    std::cerr << "visit order\n";
    return 1;
  }

  index.visit([](std::int64_t key, std::int64_t& deadline) {
    deadline += key * 1000;
    return false;
  });
  if (index.get(0) != 100 || index.get(1) != 1010 || index.get(2) != 2020) {
    std::cerr << "deadline update through visit\n";
    return 1;
  }

  order.clear();
  index.visit([&](std::int64_t key, std::int64_t&) {
    order.push_back(key);
    return key == 2;
  });
  if (order != std::vector<std::int64_t>{0, 1, 2} || index.size() != 2 ||
      index.get(2).has_value() || index.get(1) != 1010) {
    std::cerr << "visit removal\n";
    return 1;
  }

  index.put(1, 99);
  if (index.size() != 2 || index.get(1) != 99) {
    std::cerr << "overwrite\n";
    return 1;
  }

  DeadlineIndex grown;
  for (std::int64_t i = 0; i < 25; ++i) grown.put(1000 + i, i * 10);
  std::vector<std::int64_t> rehashed_order;
  grown.visit([&](std::int64_t key, std::int64_t&) {
    rehashed_order.push_back(key);
    return false;
  });
  if (grown.capacity() != 64 || grown.size() != 25 || grown.find(1000) != 23 ||
      grown.find(1024) != 43 || grown.find(2000) != 47 || grown.get(1000) != 0 ||
      grown.get(1024) != 240 ||
      rehashed_order != std::vector<std::int64_t>{1007, 1020, 1008, 1012, 1022, 1009, 1014,
                                                  1004, 1024, 1005, 1013, 1023, 1019, 1016,
                                                  1001, 1000, 1015, 1002, 1003, 1018, 1006,
                                                  1011, 1017, 1010, 1021}) {
    std::cerr << "growth and rehash order\n";
    return 1;
  }

  for (std::int64_t i = 0; i < 14; ++i) grown.remove(1000 + i);
  if (grown.capacity() != 32 || grown.size() != 11 || grown.get(1014) != 140 ||
      grown.get(1024) != 240) {
    std::cerr << "shrink\n";
    return 1;
  }

  DeadlineIndex zero;
  zero.put(0, 7);
  zero.put(5, 55);
  zero.remove(0);
  const bool removed = zero.size() == 1 && !zero.get(0).has_value() && zero.get(5) == 55 &&
                       zero.find(0) == 32;
  zero.put(0, 77);
  if (!removed || zero.size() != 2 || zero.get(0) != 77) {
    std::cerr << "zero removal and reinsert\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
