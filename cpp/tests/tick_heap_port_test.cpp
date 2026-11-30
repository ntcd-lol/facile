#include "facile/core/tick_heap.hpp"

#include <iostream>
#include <optional>
#include <vector>

namespace {

using facile::core::Heap;

struct Tick {
  int key = 0;
  int tag = 0;
  friend constexpr bool operator==(const Tick&, const Tick&) = default;
};

auto by_key = [](const Tick& a, const Tick& b) { return a.key <=> b.key; };
auto by_key_desc = [](const Tick& a, const Tick& b) { return b.key - a.key; };

std::vector<int> tags(const Heap<Tick>& heap) {
  std::vector<int> result;
  for (const Tick& tick : heap.values) result.push_back(tick.tag);
  return result;
}

std::vector<int> drain_tags(Heap<Tick>& heap, auto compare) {
  std::vector<int> result;
  while (auto tick = heap.pop(compare)) result.push_back(tick->tag);
  return result;
}

Heap<Tick> make_heap(std::vector<Tick> ticks) { return Heap<Tick>(std::move(ticks)); }

} // namespace

int main() {
  const std::vector<int> equal_keys{6, 4, 2, 1, 5, 3};

  Heap<Tick> blank;
  if (blank.peek() || blank.pop(by_key)) {
    std::cerr << "check 1: empty heap\n";
    return 1;
  }

  Heap<Tick> heap;
  heap.push({3, 1}, by_key);
  heap.push({1, 2}, by_key);
  heap.push({2, 3}, by_key);
  heap.push({1, 4}, by_key);
  heap.push({1, 5}, by_key);
  heap.push({0, 6}, by_key);
  if (tags(heap) != equal_keys) {
    std::cerr << "check 2: equal keys do not sift past each other\n";
    return 1;
  }

  if (!heap.peek() || heap.peek()->tag != 6) {
    std::cerr << "check 3: peek\n";
    return 1;
  }

  if (drain_tags(heap, by_key) != std::vector<int>{6, 4, 5, 2, 3, 1}) {
    std::cerr << "check 4: pop order with equal keys\n";
    return 1;
  }
  if (!heap.values.empty()) {
    std::cerr << "check 5: drained heap is empty\n";
    return 1;
  }

  auto unchanged = make_heap({{3, 1}, {1, 2}, {2, 3}, {1, 4}, {1, 5}, {0, 6}});
  unchanged.remove_if([](const Tick&) { return false; }, by_key);
  if (tags(unchanged) != std::vector<int>{1, 2, 3, 4, 5, 6}) {
    std::cerr << "check 6: remove_if with no matches\n";
    return 1;
  }

  auto even_tags = make_heap({{3, 1}, {1, 2}, {2, 3}, {1, 4}, {1, 5}, {0, 6}});
  even_tags.remove_if([](const Tick& tick) { return tick.tag % 2 == 0; }, by_key);
  if (tags(even_tags) != std::vector<int>{5, 1, 3}) {
    std::cerr << "check 7: remove_if with equal keys\n";
    return 1;
  }

  auto root = make_heap({{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {6, 7}});
  root.remove_if([](const Tick& tick) { return tick.key == 0; }, by_key);
  if (tags(root) != std::vector<int>{2, 4, 3, 7, 5, 6}) {
    std::cerr << "check 8: root removal reheapification\n";
    return 1;
  }

  // Displaced values are re-tested, and a removal of the last value retries its slot.
  auto displaced = make_heap({{0, 1}, {2, 2}, {0, 3}, {2, 4}, {1, 5}, {0, 6}});
  displaced.remove_if([](const Tick& tick) { return tick.tag % 2 == 0; }, by_key);
  if (tags(displaced) != std::vector<int>{1, 5, 3}) {
    std::cerr << "check 9: iterator-removal semantics\n";
    return 1;
  }

  Heap<Tick> reversed;
  reversed.push({3, 1}, by_key_desc);
  reversed.push({1, 2}, by_key_desc);
  reversed.push({2, 3}, by_key_desc);
  if (tags(reversed) != std::vector<int>{1, 2, 3} ||
      drain_tags(reversed, by_key_desc) != std::vector<int>{1, 3, 2}) {
    std::cerr << "check 10: reversed comparator\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
