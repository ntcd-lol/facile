#include "facile/core/nbt.hpp"
#include "facile/core/position.hpp"
#include "facile/core/random.hpp"

#include <cassert>
#include <iostream>

int main() {
  using namespace facile::core;

  // Position packing/unpacking and floor division behavior.
  const BlockPos b{-33'554'432, -2048, 33'554'431};
  if (BlockPos::unpack(b.pack()) != b) {
    std::cerr << "block pack/unpack failed\n";
    return 1;
  }
  const SectionPos s{-2'097'152, -524'288, 2'097'151};
  if (SectionPos::unpack(s.pack()) != s) {
    std::cerr << "section pack/unpack failed\n";
    return 1;
  }
  const ChunkPos c{static_cast<std::int32_t>(0x80000000u), 0x7fffffff};
  if (ChunkPos::unpack(c.pack()) != c) {
    std::cerr << "chunk pack/unpack failed\n";
    return 1;
  }
  if (BlockPos(-1, -1, -1).chunk() != ChunkPos(-1, -1)) {
    std::cerr << "chunk floor division failed\n";
    return 1;
  }
  if (section_of(BlockPos(-17, -17, -17)) != SectionPos(-2, -2, -2)) {
    std::cerr << "section floor division failed\n";
    return 1;
  }

  // LegacyRandom basic deterministic sequence checks (seed 0).
  LegacyRandom r(0);
  // Java Random(seed=0) first nextInt() is -1155484576.
  if (r.next_int() != -1155484576) {
    std::cerr << "legacy random next_int mismatch: " << r.state() << "\n";
    return 1;
  }
  r.set_seed(0);
  if (r.next_int_bound(10) < 0 || r.next_int_bound(10) >= 10) {
    std::cerr << "next_int_bound out of range\n";
    return 1;
  }

  // NBT bootstrap model.
  auto root = nbt::Tag::compound();
  (*root.as_compound())["name"] = nbt::Tag::string("facile");
  (*root.as_compound())["ver"] = nbt::Tag::int_(777);
  auto list = nbt::Tag::list();
  list.as_list()->push_back(nbt::Tag::byte(1));
  list.as_list()->push_back(nbt::Tag::byte(2));
  (*root.as_compound())["bytes"] = list;
  if (!root.get("name") || root.get("name")->type() != nbt::Type::String) {
    std::cerr << "nbt string missing\n";
    return 1;
  }
  if (!root.get("bytes") || !root.get("bytes")->as_list() || root.get("bytes")->as_list()->size() != 2) {
    std::cerr << "nbt list missing\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
