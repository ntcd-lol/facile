#include "facile/core/block_box_iter.hpp"

#include <iostream>
#include <vector>

int main() {
  using namespace facile::core;
  // ordering inclusive faces (ported Rust test)
  BlockPos a{-1,0,0}, b{0,1,0};
  auto it = BlockBoxIter::between_closed(b, a); // b,a order shouldn't matter
  std::vector<BlockPos> out;
  while (it.has_next()) out.push_back(it.next());
  if (out.size() != 4) { std::cerr << "size\n"; return 1; }
  if (out[0] != a || out[1] != BlockPos{0,0,0} || out[2] != BlockPos{-1,1,0} || out[3] != b) { std::cerr << "order\n"; return 1; }

  // directional
  auto it2 = BlockBoxIter::between_corners_in_direction(a, b, Vec3{-1,0,0});
  std::vector<BlockPos> out2;
  while (it2.has_next()) out2.push_back(it2.next());
  if (out2.size() != 4) return 1;
  if (out2[0] != BlockPos{0,0,0} || out2[1] != a || out2[2] != b || out2[3] != BlockPos{-1,1,0}) { std::cerr << "dir order\n"; return 1; }

  // too large
  try {
    BlockBoxIter::between_closed(BlockPos{-2147483647-1,0,0}, BlockPos{2147483647,0,0});
    std::cerr << "should throw\n"; return 1;
  } catch (const BlockIterationTooLarge&) {}

  std::cout << "ok\n";
  return 0;
}
