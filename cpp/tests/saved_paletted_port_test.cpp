#include "facile/world/saved_paletted.hpp"

#include <iostream>

int main() {
  using namespace facile::world;
  using facile::core::nbt::Tag;
  auto air = Tag::string("minecraft:air");
  auto stone = Tag::string("minecraft:stone");
  auto c = SavedPalettedContainer::uniform(air, 16, 4);
  if (c.get(0).type() != facile::core::nbt::Type::String) return 1;
  c.set(0, stone);
  c.set(1, stone);
  if (c.palette_len() != 2) { std::cerr << "palette\n"; return 1; }
  if (c.get(0) != stone) { std::cerr << "get\n"; return 1; }
  auto nbt = c.to_nbt();
  auto back = SavedPalettedContainer::from_nbt(nbt, 16, 4);
  if (back.get(0) != stone || back.get(15) != air) { std::cerr << "roundtrip\n"; return 1; }
  // compact rebuild minimal palette preserving values.
  back.compact();
  if (back.get(0) != stone || back.get(15) != air) { std::cerr << "compact\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
