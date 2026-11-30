#include "facile/renderer/stars.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

int main() {
  using facile::renderer::stars::star_triangles;

  const auto triangles = star_triangles();
  // About 52% of the cube's random points fall inside the unit ball.
  if (!(triangles.size() >= 700 * 6 && triangles.size() < 1500 * 6)) {
    std::cerr << "star count out of range: " << triangles.size() << '\n';
    return 1;
  }
  if (triangles.size() % 6 != 0) {
    std::cerr << "star count not multiple of 6: " << triangles.size() << '\n';
    return 2;
  }
  for (const auto& p : triangles) {
    const float r = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (!(r > 99.9F && r < 100.1F)) {
      std::cerr << "star radius out of range: " << r << '\n';
      return 3;
    }
  }
  const auto again = star_triangles();
  if (triangles != again) {
    std::cerr << "star triangles not deterministic\n";
    return 4;
  }

  std::cout << "ok stars=" << (triangles.size() / 6) << " tris=" << triangles.size() << '\n';
  return 0;
}
