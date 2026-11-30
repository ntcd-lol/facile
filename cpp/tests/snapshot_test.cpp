#include "facile/core/snapshot.hpp"

#include <iostream>
#include <memory>
#include <string>

namespace {

struct Payload {
  int value = 0;
  std::string tag;
};

} // namespace

int main() {
  facile::core::SnapshotBuffer<Payload> buffer;
  if (buffer.latest() || buffer.generation() != 0) return 1;

  auto first = std::make_shared<const Payload>(Payload{1, "first"});
  buffer.publish(first);
  const auto held = buffer.latest();
  if (!held || held.get() != first.get() || held->value != 1 || buffer.generation() != 1) return 2;

  buffer.publish(Payload{2, "second"});
  const auto latest = buffer.latest();
  if (!latest || latest->value != 2 || latest->tag != "second" || buffer.generation() != 2) return 3;
  if (held->value != 1 || held->tag != "first") return 4;

  buffer.clear();
  if (buffer.latest() || buffer.generation() != 0) return 5;

  std::cout << "ok\n";
  return 0;
}
