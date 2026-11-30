#include "facile/core/message_queue.hpp"

#include <iostream>
#include <vector>

int main() {
  facile::core::MessageQueue<int> queue(2);
  if (!queue.try_push(1) || !queue.try_push(2)) return 1;
  if (queue.try_push(3)) return 2;

  auto first = queue.try_pop();
  if (!first || *first != 1) return 3;
  if (!queue.try_push(3)) return 4;

  std::vector<int> drained;
  const std::size_t count = queue.drain([&](int value) { drained.push_back(value); });
  if (count != 2 || drained.size() != 2 || drained[0] != 2 || drained[1] != 3) return 5;
  if (queue.size() != 0) return 6;

  queue.close();
  if (queue.try_push(4) || queue.push(5)) return 7;

  std::cout << "ok\n";
  return 0;
}
