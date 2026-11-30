#include "facile/core/vec3.hpp"

#include <iostream>

int main() {
  using facile::core::AABB;
  using facile::core::Vec3;
  Vec3 a{1, 2, 3};
  Vec3 b{4, 5, 6};
  auto c = a + b;
  if (c.x != 5 || c.y != 7 || c.z != 9) return 1;
  if (a.dot(b) != 32) return 1;
  AABB box{0,0,0,1,1,1};
  AABB box2{0.5,0.5,0.5,2,2,2};
  AABB box3{2,2,2,3,3,3};
  if (!box.intersects(box2)) return 1;
  if (box.intersects(box3)) return 1;
  std::cout << "ok\n";
  return 0;
}
