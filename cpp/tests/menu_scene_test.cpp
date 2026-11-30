#include "facile/ui/menu.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>

namespace {

bool near(float a, float b) { return std::abs(a - b) < 1.0e-6F; }

} // namespace

int main() {
  const facile::ui::MenuScene scene = facile::ui::build_main_menu(1280, 720);
  if (scene.buttons.size() != 5) {
    std::cerr << "expected 5 menu buttons\n";
    return 1;
  }

  const char* labels[5] = {"Singleplayer", "Multiplayer", "Minecraft Realms", "Options...",
                           "Quit Game"};
  for (std::size_t i = 0; i < 5; ++i) {
    if (scene.buttons[i].label != labels[i]) {
      std::cerr << "menu button " << i << " has the wrong label\n";
      return 1;
    }
  }

  // cx = floor(1280/2) = 640; y0 = floor(720/4) + 48 = 228.
  if (!near(scene.buttons[0].x, 540.0F) || !near(scene.buttons[0].y, 228.0F) ||
      !near(scene.buttons[0].w, 200.0F)) {
    std::cerr << "Singleplayer button geometry mismatch\n";
    return 1;
  }
  if (!near(scene.buttons[3].x, 540.0F) || !near(scene.buttons[3].y, 324.0F) ||
      !near(scene.buttons[3].w, 98.0F)) {
    std::cerr << "Options button geometry mismatch\n";
    return 1;
  }
  if (!near(scene.buttons[4].x, 642.0F) || !near(scene.buttons[4].y, 324.0F) ||
      !near(scene.buttons[4].w, 98.0F)) {
    std::cerr << "Quit Game button geometry mismatch\n";
    return 1;
  }

  const facile::ui::MenuScene restricted = facile::ui::build_main_menu(1280, 720, false);
  const bool enabled[5] = {true, false, false, true, true};
  for (std::size_t i = 0; i < 5; ++i) {
    if (restricted.buttons[i].enabled != enabled[i]) {
      std::cerr << "menu button " << i << " has the wrong enabled state\n";
      return 1;
    }
  }

  // Vanilla font/ascii.png is a 16x16 grid indexed by the raw codepoint, so 'S'
  // (83) sits at col 83 % 16 = 3, row 83 / 16 = 5.
  const float s_u0 = 3.0F / 16.0F;
  const float s_v0 = 5.0F / 16.0F;
  bool glyph_found = false;
  for (const facile::ui::MenuQuad& quad : scene.quads) {
    if (quad.texture == facile::ui::MenuTexture::FontAscii && near(quad.u0, s_u0) &&
        near(quad.v0, s_v0)) {
      glyph_found = true;
    }
  }
  if (!glyph_found) {
    std::cerr << "no FontAscii glyph quad for 'S' with u0=3/16, v0=3/16\n";
    return 1;
  }

  if (facile::ui::hit_test(scene, 600.0F, 235.0F) != 1) {
    std::cerr << "hit_test(600, 235) did not select Singleplayer\n";
    return 1;
  }
  if (facile::ui::hit_test(scene, 10.0F, 10.0F) != -1) {
    std::cerr << "hit_test(10, 10) selected a button\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
