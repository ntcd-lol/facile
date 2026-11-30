#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace facile::ui {

enum class MenuTexture : std::uint8_t {
  White,
  Panorama,
  PanoramaOverlay,
  Logo,
  Edition,
  Button,
  ButtonHighlighted,
  FontAscii
};

struct MenuQuad {
  MenuTexture texture;
  float x, y, w, h;
  float u0, v0, u1, v1;
  float r = 1, g = 1, b = 1, a = 1;
};

struct MenuButton {
  std::string label;
  float x, y, w, h;
  int id;
  bool enabled;
};

struct MenuScene {
  int width = 0, height = 0;
  std::vector<MenuQuad> quads;
  std::vector<MenuButton> buttons;
};

namespace detail {

inline void add_glyphs(std::vector<MenuQuad>& quads, const std::string& text,
                       float x, float y, float r, float g, float b) {
  constexpr float kAdvance = 6.0f;
  constexpr float kHeight = 10.0f;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x20 || c > 0x7E) continue;
    // Vanilla font_ascii.png is a 16x16 glyph grid indexed by codepoint.
    const int index = static_cast<int>(c);
    const float u0 = static_cast<float>(index % 16) / 16.0f;
    const float v0 = static_cast<float>(index / 16) / 16.0f;
    quads.push_back(MenuQuad{MenuTexture::FontAscii, x + static_cast<float>(i) * kAdvance, y,
                             kAdvance, kHeight, u0, v0, u0 + 1.0f / 16.0f,
                             v0 + 1.0f / 16.0f, r, g, b, 1.0f});
  }
}

inline void add_text(std::vector<MenuQuad>& quads, const std::string& text,
                     float x, float y, bool enabled = true) {
  const float x0 = std::floor(x + 0.5f);
  const float y0 = std::floor(y + 0.5f);
  add_glyphs(quads, text, x0 + 1.0f, y0 + 1.0f, 0.10f, 0.10f, 0.10f);
  const float shade = enabled ? 0.92f : 0.35f;
  add_glyphs(quads, text, x0, y0, shade, shade, shade);
}

} // namespace detail

inline MenuScene build_pause_menu(int width, int height, int hovered_id = -1) {
  MenuScene scene;
  scene.width = width;
  scene.height = height;

  const float w = static_cast<float>(width);
  const float h = static_cast<float>(height);
  const float cx = std::floor(w / 2.0f);

  // Darken the world behind the pause menu, like vanilla's pause screen.
  scene.quads.push_back(MenuQuad{MenuTexture::White, 0.0f, 0.0f, w, h,
                                 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.45f});

  const std::string title = "Game Menu";
  detail::add_text(scene.quads, title,
                   cx - static_cast<float>(title.size()) * 3.0f, 40.0f);

  const float y0 = std::floor(h / 4.0f) + 32.0f;
  scene.buttons.push_back(MenuButton{"Back to Game", cx - 100.0f, y0, 200.0f, 20.0f, 1, true});
  scene.buttons.push_back(MenuButton{"Options...", cx - 100.0f, y0 + 48.0f, 98.0f, 20.0f, 2, true});
  scene.buttons.push_back(MenuButton{"Quit Game", cx + 2.0f, y0 + 48.0f, 98.0f, 20.0f, 3, true});

  for (const MenuButton& button : scene.buttons) {
    const bool hovered = button.enabled && button.id == hovered_id;
    scene.quads.push_back(MenuQuad{
        hovered ? MenuTexture::ButtonHighlighted : MenuTexture::Button,
        button.x, button.y, button.w, button.h, 0.0f, 0.0f, 1.0f, 1.0f});
    const float text_x =
        button.x + (button.w - static_cast<float>(button.label.size()) * 6.0f) / 2.0f;
    detail::add_text(scene.quads, button.label, text_x, button.y + 5.0f, button.enabled);
  }

  return scene;
}

inline MenuScene build_options_menu(int width, int height, float fov_degrees,
                                    float sensitivity, int hovered_id = -1) {
  MenuScene scene;
  scene.width = width;
  scene.height = height;
  const float w = static_cast<float>(width);
  const float h = static_cast<float>(height);
  const float cx = std::floor(w / 2.0f);

  scene.quads.push_back(MenuQuad{MenuTexture::White, 0.0f, 0.0f, w, h,
                                 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.45f});
  const std::string title = "Options";
  detail::add_text(scene.quads, title, cx - static_cast<float>(title.size()) * 3.0f, 40.0f);

  const float y0 = std::floor(h / 4.0f) + 32.0f;
  const std::string fov_label = "FOV: " + std::to_string(static_cast<int>(fov_degrees));
  const std::string sens_label = "Sensitivity: " + std::to_string(static_cast<int>(sensitivity * 200.0F)) + "%";
  scene.buttons.push_back(MenuButton{fov_label, cx - 100.0f, y0, 200.0f, 20.0f, 10, true});
  scene.buttons.push_back(MenuButton{sens_label, cx - 100.0f, y0 + 24.0f, 200.0f, 20.0f, 11, true});
  scene.buttons.push_back(MenuButton{"Done", cx - 100.0f, y0 + 96.0f, 200.0f, 20.0f, 20, true});

  for (const MenuButton& button : scene.buttons) {
    const bool hovered = button.enabled && button.id == hovered_id;
    scene.quads.push_back(MenuQuad{
        hovered ? MenuTexture::ButtonHighlighted : MenuTexture::Button,
        button.x, button.y, button.w, button.h, 0.0f, 0.0f, 1.0f, 1.0f});
    const float text_x =
        button.x + (button.w - static_cast<float>(button.label.size()) * 6.0f) / 2.0f;
    detail::add_text(scene.quads, button.label, text_x, button.y + 5.0f, button.enabled);
  }

  return scene;
}

inline MenuScene build_main_menu(int width, int height,
                                 bool multiplayer_allowed = true,
                                 int hovered_id = -1) {
  MenuScene scene;
  scene.width = width;
  scene.height = height;

  const float w = static_cast<float>(width);
  const float h = static_cast<float>(height);
  const float cx = std::floor(w / 2.0f);

  // Vanilla 26.3 ships 1x1 panorama placeholders; paint the sky instead.
  constexpr int kSkyBands = 16;
  for (int band = 0; band < kSkyBands; ++band) {
    const float t = static_cast<float>(band) / static_cast<float>(kSkyBands - 1);
    const float y = h * static_cast<float>(band) / static_cast<float>(kSkyBands);
    scene.quads.push_back(MenuQuad{
        MenuTexture::White, 0.0f, y, w, h / static_cast<float>(kSkyBands) + 1.0f,
        0.0f, 0.0f, 1.0f, 1.0f,
        0.06f + 0.34f * t, 0.16f + 0.46f * t, 0.38f + 0.44f * t, 1.0f});
  }
  // A light vanilla-style tint keeps the button text readable over the sky.
  // PanoramaOverlay stand-in: the dark tint is drawn with White until the
  // overlay texture is available; the quad and its alpha stay the same.
  scene.quads.push_back(MenuQuad{MenuTexture::White, 0.0f, 0.0f, w, h,
                                 0.0f, 0.0f, 1.0f, 1.0f, 0.05f, 0.05f, 0.05f, 0.12f});
  scene.quads.push_back(MenuQuad{MenuTexture::Logo, cx - 128.0f, 30.0f, 256.0f, 44.0f,
                                 0.0f, 0.0f, 1.0f, 44.0f / 64.0f});
  scene.quads.push_back(MenuQuad{MenuTexture::Edition, cx - 64.0f, 67.0f, 128.0f, 14.0f,
                                 0.0f, 0.0f, 1.0f, 14.0f / 16.0f});

  const float y0 = std::floor(h / 4.0f) + 48.0f;
  scene.buttons.push_back(MenuButton{"Singleplayer", cx - 100.0f, y0, 200.0f, 20.0f, 1, true});
  scene.buttons.push_back(MenuButton{"Multiplayer", cx - 100.0f, y0 + 24.0f,
                                     200.0f, 20.0f, 4, multiplayer_allowed});
  scene.buttons.push_back(MenuButton{"Minecraft Realms", cx - 100.0f, y0 + 48.0f,
                                     200.0f, 20.0f, 8, multiplayer_allowed});
  scene.buttons.push_back(MenuButton{"Options...", cx - 100.0f, y0 + 96.0f,
                                     98.0f, 20.0f, 3, true});
  scene.buttons.push_back(MenuButton{"Quit Game", cx + 2.0f, y0 + 96.0f,
                                     98.0f, 20.0f, 2, true});

  for (const MenuButton& button : scene.buttons) {
    const bool hovered = button.enabled && button.id == hovered_id;
    scene.quads.push_back(MenuQuad{
        hovered ? MenuTexture::ButtonHighlighted : MenuTexture::Button,
        button.x, button.y, button.w, button.h, 0.0f, 0.0f, 1.0f, 1.0f});
    const float text_x = button.x + (button.w - static_cast<float>(button.label.size()) * 6.0f) / 2.0f;
    detail::add_text(scene.quads, button.label, text_x, button.y + 5.0f, button.enabled);
  }

  const std::string version = "facile 0.1.0 (C++)";
  detail::add_text(scene.quads, version, 2.0f, h - 10.0f);
  const std::string attribution = "Not affiliated with Mojang or Microsoft";
  detail::add_text(scene.quads, attribution,
                   w - 2.0f - static_cast<float>(attribution.size()) * 6.0f, h - 10.0f);

  return scene;
}

inline int hit_test(const MenuScene& scene, float x, float y) {
  for (auto it = scene.buttons.rbegin(); it != scene.buttons.rend(); ++it) {
    if (!it->enabled) continue;
    if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) {
      return it->id;
    }
  }
  return -1;
}

} // namespace facile::ui
