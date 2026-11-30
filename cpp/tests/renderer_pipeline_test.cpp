#include "facile/renderer/renderer.hpp"
#include "facile/renderer/triangle_shaders.hpp"

#include <iostream>

int main() {
  using namespace facile::renderer;

  constexpr std::uint32_t kSpirvMagic = 0x07230203u;
  if (shaders::kTriangleVertSpv_words < 8 || shaders::kTriangleVertSpv[0] != kSpirvMagic) return 1;
  if (shaders::kTriangleFragSpv_words < 8 || shaders::kTriangleFragSpv[0] != kSpirvMagic) return 2;

  Renderer::Config invalid;
  invalid.width = 0;
  Renderer renderer(invalid);
  if (renderer.init()) return 3; // invalid config must fail before touching SDL/GPU

  std::cout << "ok\n";
  return 0;
}
