#include "facile/renderer/renderer.hpp"

#include <cstdlib>
#include <iostream>

int main(int argc, char** argv) {
  int frames = argc > 1 ? std::atoi(argv[1]) : 300;
  if (frames <= 0) frames = 300;

  facile::renderer::Renderer::Config config;
  config.title = "facile renderer demo";
  config.width = 960;
  config.height = 540;
  config.draw_test_triangle = true;
  facile::renderer::Renderer renderer(config);
  if (!renderer.init()) {
    std::cerr << "renderer init failed\n";
    return 1;
  }

  for (int frame = 0; frame < frames; ++frame) {
    bool resized = false;
    if (!renderer.poll_events(resized)) break;
    if (resized && !renderer.recreate_swapchain()) return 2;
    if (!renderer.render_triangle()) return 3;
  }
  return 0;
}
