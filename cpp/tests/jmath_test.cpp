#include "facile/core/jmath.hpp"

#include <iostream>

int main() {
  using namespace facile::core::jmath;
  if (floor_div(-1, 16) != -1) { std::cerr << "floor_div -1/16\n"; return 1; }
  if (floor_div(-17, 16) != -2) { std::cerr << "floor_div -17/16\n"; return 1; }
  if (floor_mod(-1, 16) != 15) { std::cerr << "floor_mod -1%16\n"; return 1; }
  if (floor_mod(-17, 16) != 15) { std::cerr << "floor_mod -17%16\n"; return 1; }
  if (floor_to_int(-0.1) != -1) { std::cerr << "floor_to_int\n"; return 1; }
  if (clamp(5, 0, 3) != 3) { std::cerr << "clamp\n"; return 1; }
  if (positive_mod(-1, 16) != 15) { std::cerr << "positive_mod\n"; return 1; }
  if (lerp(0.0, 10.0, 0.25) != 2.5) { std::cerr << "lerp\n"; return 1; }
  if (facile::core::jmath::round(-2.5) != -2 || facile::core::jmath::round(2.5) != 3 || facile::core::jmath::round(0.5) != 1) { std::cerr << "round\n"; return 1; }
  if (round_f32(-2.5f) != -2 || round_f32(2.5f) != 3) { std::cerr << "round_f32\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
