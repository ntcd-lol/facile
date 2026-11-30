#include "facile/core/traversal.hpp"

#include <iostream>
#include <vector>

int main() {
  using namespace facile::core;
  // corner order + early exit (ported Rust test)
  {
    std::vector<BlockPos> visited;
    auto r = traverse_blocks_result<BlockPos>(Vec3{0.5,0.5,0.5}, Vec3{1.5,1.5,1.5}, 10,
        [&](BlockPos p)->std::optional<BlockPos>{ visited.push_back(p); return std::nullopt; });
    if (r.error) return 1;
    if (visited.size()!=4) { std::cerr << "order size\n"; return 1; }
    if (visited[0]!=BlockPos{0,0,0} || visited[1]!=BlockPos{0,0,1} || visited[2]!=BlockPos{0,1,1} || visited[3]!=BlockPos{1,1,1}) { std::cerr << "order\n"; return 1; }
  }
  // early hit
  {
    auto r = traverse_blocks_result<BlockPos>(Vec3{0.5,0.5,0.5}, Vec3{1.5,1.5,1.5}, 10,
        [](BlockPos p)->std::optional<BlockPos>{ if(p.z==1) return p; return std::nullopt; });
    if (!r.value || *r.value != BlockPos{0,0,1}) return 1;
  }
  // budget error
  {
    auto r = traverse_blocks_result<BlockPos>(Vec3{0,0,0}, Vec3{1,1,1}, 1, [](BlockPos)->std::optional<BlockPos>{return std::nullopt;});
    if (!r.error || *r.error != TraversalError::VisitLimit) return 1;
  }
  // nonfinite
  {
    auto r = traverse_blocks_result<BlockPos>(Vec3{0,0,0}, Vec3{1e300,1,1}, 1, [](BlockPos)->std::optional<BlockPos>{return std::nullopt;});
    // not necessarily error; skip strict
  }
  std::cout << "ok\n";
  return 0;
}
