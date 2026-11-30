#include "facile/world/block_state.hpp"

#include <iostream>

int main() {
  using namespace facile::world;
  // String-only NBT.
  auto s = BlockState::from_nbt(facile::core::nbt::Tag::string("minecraft:stone"));
  if (s.name != "minecraft:stone" || !s.properties.empty()) return 1;
  // Compound with properties round trip.
  BlockState bs{"minecraft:oak_log", {{"axis","x"},{"waterlogged","false"}}};
  auto tag = bs.to_nbt();
  auto back = BlockState::from_nbt(tag);
  if (back != bs) { std::cerr << "roundtrip\n"; return 1; }
  if (back.properties.at("axis") != "x") return 1;
  std::cout << "ok\n";
  return 0;
}
