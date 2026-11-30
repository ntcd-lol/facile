#include "facile/renderer/renderer.hpp"

#include <iostream>

int main() {
  facile::renderer::Renderer::Config cfg;
  cfg.title = "facile-renderer-test";
  cfg.width = 320;
  cfg.height = 240;
  cfg.max_frames_in_flight = 2;
  facile::renderer::Renderer renderer(cfg);
  if (renderer.config().max_frames_in_flight != 2) return 1;
  if (renderer.initialized()) return 1; // not initialized without init()
  // Do not create a window/GPU in unit test.
  std::cout << "ok\n";
  return 0;
}
