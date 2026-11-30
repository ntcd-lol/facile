#pragma once

#include "facile/core/random.hpp"
#include "facile/core/text_component.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace facile::ui::hud {

struct PoseOpTranslate {
  float x = 0.0F;
  float y = 0.0F;
  [[nodiscard]] bool operator==(const PoseOpTranslate&) const = default;
};
struct PoseOpScale {
  float x = 1.0F;
  float y = 1.0F;
  [[nodiscard]] bool operator==(const PoseOpScale&) const = default;
};
using PoseOp = std::variant<PoseOpTranslate, PoseOpScale>;

using Pose = std::array<float, 6>;
inline constexpr Pose kIdentity{1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F};

// Applies op like JOML's translate / scale (same float order).
inline void pose_apply(Pose& m, const PoseOp& op) {
  if (const auto* t = std::get_if<PoseOpTranslate>(&op)) {
    m[4] += m[0] * t->x + m[2] * t->y;
    m[5] += m[1] * t->x + m[3] * t->y;
  } else if (const auto* s = std::get_if<PoseOpScale>(&op)) {
    m[0] *= s->x;
    m[1] *= s->x;
    m[2] *= s->y;
    m[3] *= s->y;
  }
}

enum class Blend : std::uint8_t { Textured, Vignette, Nausea, Crosshair };

[[nodiscard]] inline std::string_view blend_pipeline(Blend blend) {
  switch (blend) {
    case Blend::Textured:
      return "pipeline/gui_textured";
    case Blend::Vignette:
      return "pipeline/vignette";
    case Blend::Nausea:
      return "pipeline/gui_nausea_overlay";
    case Blend::Crosshair:
      return "pipeline/crosshair";
  }
  return "pipeline/gui_textured";
}

inline constexpr std::uint32_t kWhite = 0xFFFF'FFFFu;

struct GuiDrawSprite {
  std::string sprite;
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  std::optional<std::array<int, 4>> region;
  std::uint32_t color = kWhite;
  Blend blend = Blend::Textured;
  [[nodiscard]] bool operator==(const GuiDrawSprite&) const = default;
};

struct GuiDrawAtlasSprite {
  std::string sprite;
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  std::uint32_t color = kWhite;
  [[nodiscard]] bool operator==(const GuiDrawAtlasSprite&) const = default;
};

struct GuiDrawBlit {
  std::string texture;
  Blend blend = Blend::Textured;
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  std::array<float, 2> uv{0.0F, 0.0F};
  std::array<int, 2> src{0, 0};
  std::array<int, 2> tex{0, 0};
  std::uint32_t color = kWhite;
  [[nodiscard]] bool operator==(const GuiDrawBlit&) const = default;
};

struct GuiDrawFill {
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;
  std::uint32_t color = 0;
  [[nodiscard]] bool operator==(const GuiDrawFill&) const = default;
};

struct GuiDrawText {
  facile::core::TextComponent text;
  int x = 0;
  int y = 0;
  std::uint32_t color = kWhite;
  bool shadow = false;
  [[nodiscard]] bool operator==(const GuiDrawText& o) const {
    return x == o.x && y == o.y && color == o.color && shadow == o.shadow &&
           text.plain() == o.text.plain() && text.style().color == o.text.style().color &&
           text.style().bold == o.text.style().bold && text.style().italic == o.text.style().italic;
  }
};

struct GuiDrawItem {
  std::uint32_t slot = 0;
  int x = 0;
  int y = 0;
  int seed = 0;
  std::array<float, 2> scale{1.0F, 1.0F};
  std::array<float, 2> pivot{0.0F, 0.0F};
  [[nodiscard]] bool operator==(const GuiDrawItem&) const = default;
};

struct GuiDrawPush {
  std::vector<PoseOp> ops;
  [[nodiscard]] bool operator==(const GuiDrawPush&) const = default;
};
struct GuiDrawPop {
  [[nodiscard]] bool operator==(const GuiDrawPop&) const = default;
};

using GuiDraw = std::variant<GuiDrawSprite, GuiDrawAtlasSprite, GuiDrawBlit, GuiDrawFill,
                             GuiDrawText, GuiDrawItem, GuiDrawPush, GuiDrawPop>;

// The highest top, in GUI px, of the draws that sit on the view (None for none).
[[nodiscard]] inline std::optional<int> draws_top(const std::vector<GuiDraw>& draws) {
  bool any = false;
  int best = 0;
  for (const GuiDraw& d : draws) {
    std::optional<int> y;
    if (const auto* s = std::get_if<GuiDrawSprite>(&d)) y = s->y;
    else if (const auto* a = std::get_if<GuiDrawAtlasSprite>(&d)) y = a->y;
    else if (const auto* b = std::get_if<GuiDrawBlit>(&d)) y = b->y;
    else if (const auto* t = std::get_if<GuiDrawText>(&d)) y = t->y;
    else if (const auto* i = std::get_if<GuiDrawItem>(&d)) y = i->y;
    else if (const auto* f = std::get_if<GuiDrawFill>(&d)) y = f->y0;
    if (y && (!any || *y < best)) {
      best = *y;
      any = true;
    }
  }
  if (any) return best;
  return std::nullopt;
}

[[nodiscard]] inline GuiDraw sprite_draw(std::string name, int x, int y, int w, int h) {
  return GuiDrawSprite{std::move(name), x, y, w, h, std::nullopt, kWhite, Blend::Textured};
}

[[nodiscard]] inline GuiDraw region_draw(std::string name, std::array<int, 2> size,
                                         std::array<int, 2> uv, std::array<int, 2> at, int w,
                                         int h) {
  return GuiDrawSprite{std::move(name), at[0], at[1], w, h,
                       std::array<int, 4>{size[0], size[1], uv[0], uv[1]}, kWhite,
                       Blend::Textured};
}

[[nodiscard]] inline GuiDraw crosshair_blend(GuiDraw d) {
  if (auto* s = std::get_if<GuiDrawSprite>(&d)) s->blend = Blend::Crosshair;
  return d;
}

// graphics.fill: the corners are sorted.
[[nodiscard]] inline GuiDraw fill(int x0, int y0, int x1, int y1, std::uint32_t color) {
  return GuiDrawFill{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1),
                     color};
}

// graphics.text: dropped when fully transparent.
inline void text_draw(std::vector<GuiDraw>& out, facile::core::TextComponent text, int x, int y,
                      std::uint32_t color, bool shadow) {
  if ((color >> 24) != 0) {
    out.push_back(GuiDrawText{std::move(text), x, y, color, shadow});
  }
}

// Mth.floor.
[[nodiscard]] inline int floor_i(float x) {
  const int i = static_cast<int>(x);
  return (x < static_cast<float>(i)) ? i - 1 : i;
}
// Mth.ceil.
[[nodiscard]] inline int ceil_i(float x) {
  const int i = static_cast<int>(x);
  return (x > static_cast<float>(i)) ? i + 1 : i;
}
// ARGB.as8BitChannel.
[[nodiscard]] inline std::uint32_t as8(float v) {
  return static_cast<std::uint32_t>(floor_i(v * 255.0F));
}
// ARGB.white(float).
[[nodiscard]] inline std::uint32_t white(float alpha) {
  return (as8(alpha) << 24) | 0xFF'FFFFu;
}
// ARGB.color(a, r, g, b).
[[nodiscard]] inline std::uint32_t argb(std::uint32_t a, std::uint32_t r, std::uint32_t g,
                                        std::uint32_t b) {
  return ((a & 255u) << 24) | ((r & 255u) << 16) | ((g & 255u) << 8) | (b & 255u);
}
// ARGB.colorFromFloat.
[[nodiscard]] inline std::uint32_t color_from_float(float a, float r, float g, float b) {
  return argb(as8(a), as8(r), as8(g), as8(b));
}
// ARGB.multiply.
[[nodiscard]] inline std::uint32_t multiply(std::uint32_t l, std::uint32_t r) {
  if (l == kWhite) return r;
  if (r == kWhite) return l;
  const auto c = [&](std::uint32_t s) {
    return (((l >> s) & 255u) * ((r >> s) & 255u)) / 255u;
  };
  return argb(c(24), c(16), c(8), c(0));
}
// Mth.lerpDiscrete.
[[nodiscard]] inline int lerp_discrete(float alpha, int p0, int p1) {
  return p0 + floor_i(alpha * static_cast<float>(p1 - p0 - 1)) + (alpha > 0.0F ? 1 : 0);
}
// Mth.hsvToArgb.
[[nodiscard]] inline std::uint32_t hsv_to_argb(float hue, float saturation, float value,
                                               std::uint32_t alpha) {
  const int h = static_cast<int>(hue * 6.0F) % 6;
  const float f = hue * 6.0F - static_cast<float>(h);
  const float p = value * (1.0F - saturation);
  const float q = value * (1.0F - f * saturation);
  const float t = value * (1.0F - (1.0F - f) * saturation);
  float rv = 0.0F, gv = 0.0F, bv = 0.0F;
  switch (h) {
    case 0: rv = value; gv = t; bv = p; break;
    case 1: rv = q; gv = value; bv = p; break;
    case 2: rv = p; gv = value; bv = t; break;
    case 3: rv = p; gv = q; bv = value; break;
    case 4: rv = t; gv = p; bv = value; break;
    default: rv = value; gv = p; bv = q; break;
  }
  const auto c = [](float v) {
    return static_cast<std::uint32_t>(
        std::clamp(static_cast<int>(v * 255.0F), 0, 255));
  };
  return argb(alpha, c(rv), c(gv), c(bv));
}

// Options.getBackgroundColor(float): chat_only = backgroundForChatOnly.
[[nodiscard]] inline std::uint32_t background_color(bool chat_only, double opacity, float def) {
  const float a = chat_only ? def : static_cast<float>(opacity);
  return color_from_float(a, 0.0F, 0.0F, 0.0F);
}

struct HotbarInputs {
  int selected = 0;
  bool right_handed = true;
  bool offhand = false;
  std::array<std::optional<float>, 9> slots{};
  float offhand_pop = 0.0F;
  std::optional<float> attack;
};

[[nodiscard]] inline std::vector<GuiDraw> hotbar(int w, int h, const HotbarInputs& i) {
  std::vector<GuiDraw> out;
  const int center = w / 2;
  out.push_back(sprite_draw("hud/hotbar", center - 91, h - 22, 182, 22));
  out.push_back(sprite_draw("hud/hotbar_selection", center - 91 - 1 + i.selected * 20, h - 22 - 1,
                            24, 23));
  const bool offhand_left = i.right_handed;
  if (i.offhand) {
    if (offhand_left) {
      out.push_back(sprite_draw("hud/hotbar_offhand_left", center - 91 - 29, h - 23, 29, 24));
    } else {
      out.push_back(sprite_draw("hud/hotbar_offhand_right", center + 91, h - 23, 29, 24));
    }
  }
  const auto slot_draw = [&](std::uint32_t slot, int x, int y, int seed, float pop) {
    std::array<float, 2> scale{1.0F, 1.0F};
    std::array<float, 2> pivot{0.0F, 0.0F};
    if (pop > 0.0F) {
      const float squeeze = 1.0F + pop / 5.0F;
      scale = {1.0F / squeeze, (squeeze + 1.0F) / 2.0F};
      pivot = {static_cast<float>(x + 8), static_cast<float>(y + 12)};
    }
    out.push_back(GuiDrawItem{slot, x, y, seed, scale, pivot});
  };
  int seed = 1;
  for (int n = 0; n < 9; ++n) {
    if (i.slots[static_cast<std::size_t>(n)].has_value()) {
      slot_draw(static_cast<std::uint32_t>(n), center - 90 + n * 20 + 2, h - 16 - 3, seed,
                *i.slots[static_cast<std::size_t>(n)]);
    }
    ++seed;
  }
  if (i.offhand) {
    const int x = offhand_left ? center - 91 - 26 : center + 91 + 10;
    slot_draw(40, x, h - 16 - 3, seed, i.offhand_pop);
  }
  if (i.attack.has_value() && *i.attack < 1.0F) {
    const int y = h - 20;
    const int x = offhand_left ? center + 91 + 6 : center - 91 - 22;
    const int progress = static_cast<int>(*i.attack * 19.0F);
    out.push_back(sprite_draw("hud/hotbar_attack_indicator_background", x, y, 18, 18));
    out.push_back(region_draw("hud/hotbar_attack_indicator_progress", {18, 18}, {0, 18 - progress},
                              {x, y + 18 - progress}, 18, progress));
  }
  return out;
}

[[nodiscard]] inline bool full_attack_indicator(float scale, float delay,
                                                std::optional<bool> target) {
  return scale >= 1.0F && delay > 5.0F && target.has_value() && *target;
}

[[nodiscard]] inline std::vector<GuiDraw> crosshair_draws(int w, int h, std::optional<float> attack,
                                                          bool full) {
  std::vector<GuiDraw> out;
  out.push_back(sprite_draw("hud/crosshair", (w - 15) / 2, (h - 15) / 2, 15, 15));
  if (attack.has_value()) {
    const int x = w / 2 - 8;
    const int y = h / 2 - 7 + 16;
    if (full) {
      out.push_back(sprite_draw("hud/crosshair_attack_indicator_full", x, y, 16, 16));
    } else if (*attack < 1.0F) {
      const int progress = static_cast<int>(*attack * 17.0F);
      out.push_back(sprite_draw("hud/crosshair_attack_indicator_background", x, y, 16, 4));
      out.push_back(region_draw("hud/crosshair_attack_indicator_progress", {16, 4}, {0, 0},
                                {x, y}, progress, 4));
    }
  }
  return out;
}

[[nodiscard]] inline std::vector<GuiDraw> crosshair(int w, int h, std::optional<float> attack,
                                                    bool full) {
  auto draws = crosshair_draws(w, h, attack, full);
  for (auto& d : draws) d = crosshair_blend(std::move(d));
  return draws;
}

[[nodiscard]] inline std::uint32_t opaque_color(std::uint32_t color) {
  return ((color >> 24) == 0) ? (color | 0xFF00'0000u) : color;
}

[[nodiscard]] inline std::vector<GuiDraw> experience_colored(
    std::array<std::optional<std::uint32_t>, 2> colors, int w, int h, float progress, int level,
    bool bar, const std::function<int(std::string_view)>& width) {
  std::vector<GuiDraw> out;
  if (bar) {
    const int left = w / 2 - 91;
    const int top = h - 32 + 3;
    const int filled = static_cast<int>(progress * 183.0F);
    out.push_back(sprite_draw("hud/experience_bar_background", left, top, 182, 5));
    if (filled > 0) {
      out.push_back(region_draw("hud/experience_bar_progress", {182, 5}, {0, 0}, {left, top},
                                filled, 5));
    }
  }
  if (level > 0) {
    const std::string text = std::to_string(level);
    const int x = (w - width(text)) / 2;
    const int y = h - 24 - 9 - 2;
    const std::pair<int, int> offsets[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (auto [dx, dy] : offsets) {
      const std::uint32_t oc = colors[1].has_value() ? opaque_color(*colors[1]) : 0xFF00'0000u;
      text_draw(out, facile::core::TextComponent::literal(text), x + dx, y + dy, oc, false);
    }
    const std::uint32_t nc = colors[0].has_value() ? opaque_color(*colors[0]) : 0xFF80'FF20u;
    text_draw(out, facile::core::TextComponent::literal(text), x, y, nc, false);
  }
  return out;
}

[[nodiscard]] inline std::vector<GuiDraw> experience(int w, int h, float progress, int level,
                                                     bool bar,
                                                     const std::function<int(std::string_view)>& width) {
  return experience_colored({std::nullopt, std::nullopt}, w, h, progress, level, bar, width);
}

enum class HeartKind : std::uint8_t { Normal, Poisoned, Withered, Frozen };

struct HealthHud {
  int last_health = 0;
  int display_health = 0;
  std::int64_t last_health_time = 0;
  std::int64_t health_blink_time = 0;
  int last_bubble_pop_sound = 0;
  std::optional<std::pair<float, float>> bubble_pop_sound;
};

struct HealthInputs {
  int tick = 0;
  std::int64_t millis = 0;
  float health = 0.0F;
  float max_health = 0.0F;
  float absorption = 0.0F;
  int armor = 0;
  int food = 0;
  float saturation = 0.0F;
  HeartKind kind = HeartKind::Normal;
  bool regeneration = false;
  bool hunger = false;
  bool hardcore = false;
  bool damage_cooldown = false;
  int air = 0;
  int max_air = 0;
  bool under_water = false;
  int vehicle_hearts = 0;
};

[[nodiscard]] inline int vehicle_max_hearts(float max_health) {
  return std::min((static_cast<int>(max_health + 0.5F)) / 2, 30);
}

[[nodiscard]] inline std::vector<GuiDraw> vehicle_health(int w, int h, int hearts, float health) {
  std::vector<GuiDraw> out;
  const int current = static_cast<int>(std::ceil(static_cast<double>(health)));
  const int x_right = w / 2 + 91;
  int yo = h - 39;
  int hs = hearts;
  int base = 0;
  while (hs > 0) {
    const int row = std::min(hs, 10);
    hs -= row;
    for (int i = 0; i < row; ++i) {
      const int xo = x_right - i * 8 - 9;
      out.push_back(sprite_draw("hud/heart/vehicle_container", xo, yo, 9, 9));
      if (i * 2 + 1 + base < current) {
        out.push_back(sprite_draw("hud/heart/vehicle_full", xo, yo, 9, 9));
      }
      if (i * 2 + 1 + base == current) {
        out.push_back(sprite_draw("hud/heart/vehicle_half", xo, yo, 9, 9));
      }
    }
    yo -= 10;
    base += 20;
  }
  return out;
}

[[nodiscard]] inline std::string_view heart_sprite(std::optional<HeartKind> kind, bool absorbing,
                                                   bool hardcore, bool half, bool blink) {
  constexpr std::array<std::string_view, 8> container{
      "hud/heart/container", "hud/heart/container_blinking",
      "hud/heart/container", "hud/heart/container_blinking",
      "hud/heart/container_hardcore", "hud/heart/container_hardcore_blinking",
      "hud/heart/container_hardcore", "hud/heart/container_hardcore_blinking"};
  constexpr std::array<std::string_view, 8> absorb{
      "hud/heart/absorbing_full", "hud/heart/absorbing_full_blinking",
      "hud/heart/absorbing_half", "hud/heart/absorbing_half_blinking",
      "hud/heart/absorbing_hardcore_full", "hud/heart/absorbing_hardcore_full_blinking",
      "hud/heart/absorbing_hardcore_half", "hud/heart/absorbing_hardcore_half_blinking"};
  constexpr std::array<std::string_view, 8> normal{
      "hud/heart/full", "hud/heart/full_blinking",
      "hud/heart/half", "hud/heart/half_blinking",
      "hud/heart/hardcore_full", "hud/heart/hardcore_full_blinking",
      "hud/heart/hardcore_half", "hud/heart/hardcore_half_blinking"};
  constexpr std::array<std::string_view, 8> poisoned{
      "hud/heart/poisoned_full", "hud/heart/poisoned_full_blinking",
      "hud/heart/poisoned_half", "hud/heart/poisoned_half_blinking",
      "hud/heart/poisoned_hardcore_full", "hud/heart/poisoned_hardcore_full_blinking",
      "hud/heart/poisoned_hardcore_half", "hud/heart/poisoned_hardcore_half_blinking"};
  constexpr std::array<std::string_view, 8> withered{
      "hud/heart/withered_full", "hud/heart/withered_full_blinking",
      "hud/heart/withered_half", "hud/heart/withered_half_blinking",
      "hud/heart/withered_hardcore_full", "hud/heart/withered_hardcore_full_blinking",
      "hud/heart/withered_hardcore_half", "hud/heart/withered_hardcore_half_blinking"};
  constexpr std::array<std::string_view, 8> frozen{
      "hud/heart/frozen_full", "hud/heart/frozen_full_blinking",
      "hud/heart/frozen_half", "hud/heart/frozen_half_blinking",
      "hud/heart/frozen_hardcore_full", "hud/heart/frozen_hardcore_full_blinking",
      "hud/heart/frozen_hardcore_half", "hud/heart/frozen_hardcore_half_blinking"};
  const auto& table = !kind.has_value() ? container
                      : absorbing         ? absorb
                      : (*kind == HeartKind::Normal) ? normal
                      : (*kind == HeartKind::Poisoned) ? poisoned
                      : (*kind == HeartKind::Withered) ? withered
                                                       : frozen;
  const std::size_t idx = (hardcore ? 4u : 0u) + (half ? 2u : 0u) + (blink ? 1u : 0u);
  return table[idx];
}

[[nodiscard]] inline std::vector<GuiDraw> health_layout(HealthHud& self, const HealthInputs& i,
                                                        int w, int h) {
  std::vector<GuiDraw> out;
  const std::int64_t tick = static_cast<std::int64_t>(i.tick);
  const int current = ceil_i(i.health);
  const bool blink = self.health_blink_time > tick &&
                     ((self.health_blink_time - tick) / 3 % 2 == 1);
  if (current < self.last_health && i.damage_cooldown) {
    self.last_health_time = i.millis;
    self.health_blink_time = tick + 20;
  } else if (current > self.last_health && i.damage_cooldown) {
    self.last_health_time = i.millis;
    self.health_blink_time = tick + 10;
  }
  if (i.millis - self.last_health_time > 1000) {
    self.display_health = current;
    self.last_health_time = i.millis;
  }
  self.last_health = current;
  const int old = self.display_health;
  facile::core::LegacyRandom random(static_cast<std::int64_t>(static_cast<std::uint32_t>(
      static_cast<std::int32_t>(i.tick) * 312871)));
  const auto next = [&](int bound) { return random.next_int_bound(bound); };
  const int x_left = w / 2 - 91;
  const int x_right = w / 2 + 91;
  const int y_base = h - 39;
  const float max_health = std::max(i.max_health, static_cast<float>(std::max(old, current)));
  const int absorption = ceil_i(i.absorption);
  const int rows = ceil_i((max_health + static_cast<float>(absorption)) / 2.0F / 10.0F);
  const int row_height = std::max(10 - (rows - 2), 3);
  int y_air = y_base - 10;
  const int offset_index =
      i.regeneration ? (i.tick % ceil_i(max_health + 5.0F)) : -1;
  if (i.armor > 0) {
    const int y = y_base - (rows - 1) * row_height - 10;
    for (int n = 0; n < 10; ++n) {
      const int x = x_left + n * 8;
      if (n * 2 + 1 < i.armor) out.push_back(sprite_draw("hud/armor_full", x, y, 9, 9));
      if (n * 2 + 1 == i.armor) out.push_back(sprite_draw("hud/armor_half", x, y, 9, 9));
      if (n * 2 + 1 > i.armor) out.push_back(sprite_draw("hud/armor_empty", x, y, 9, 9));
    }
  }
  const int containers = static_cast<int>(std::ceil(static_cast<double>(max_health / 2.0F)));
  const int absorb_containers = static_cast<int>(std::ceil(static_cast<double>(absorption) / 2.0));
  for (int c = containers + absorb_containers - 1; c >= 0; --c) {
    const int row = c / 10;
    const int column = c % 10;
    const int x = x_left + column * 8;
    int y = y_base - row * row_height;
    if (current + absorption <= 4) y += next(2);
    if (c < containers && c == offset_index) y -= 2;
    out.push_back(sprite_draw(std::string(heart_sprite(std::nullopt, false, i.hardcore, false, blink)),
                              x, y, 9, 9));
    const int halves = c * 2;
    if (c >= containers) {
      const int ah = halves - containers * 2;
      if (ah < absorption) {
        const bool withered = i.kind == HeartKind::Withered;
        const auto name = heart_sprite(std::optional<HeartKind>(i.kind), !withered, i.hardcore,
                                       ah + 1 == absorption, false);
        out.push_back(sprite_draw(std::string(name), x, y, 9, 9));
      }
    }
    if (blink && halves < old) {
      const auto name = heart_sprite(std::optional<HeartKind>(i.kind), false, i.hardcore,
                                     halves + 1 == old, true);
      out.push_back(sprite_draw(std::string(name), x, y, 9, 9));
    }
    if (halves < current) {
      const auto name = heart_sprite(std::optional<HeartKind>(i.kind), false, i.hardcore,
                                     halves + 1 == current, false);
      out.push_back(sprite_draw(std::string(name), x, y, 9, 9));
    }
  }
  if (i.vehicle_hearts == 0) {
    const char* empty;
    const char* half;
    const char* full;
    if (i.hunger) {
      empty = "hud/food_empty_hunger"; half = "hud/food_half_hunger"; full = "hud/food_full_hunger";
    } else {
      empty = "hud/food_empty"; half = "hud/food_half"; full = "hud/food_full";
    }
    for (int n = 0; n < 10; ++n) {
      int y = y_base;
      if (i.saturation <= 0.0F && i.tick % (i.food * 3 + 1) == 0) y += next(3) - 1;
      const int x = x_right - n * 8 - 9;
      out.push_back(sprite_draw(empty, x, y, 9, 9));
      if (n * 2 + 1 < i.food) out.push_back(sprite_draw(full, x, y, 9, 9));
      if (n * 2 + 1 == i.food) out.push_back(sprite_draw(half, x, y, 9, 9));
    }
    y_air -= 10;
  }
  const int max_air = std::max(i.max_air, 1);
  const int air = std::clamp(i.air, 0, max_air);
  if (i.under_water || air < max_air) {
    const int arows = static_cast<int>(std::ceil(static_cast<double>(i.vehicle_hearts) / 10.0));
    const int y = y_air - (arows - 1) * 10;
    const auto bubble = [&](int offset) {
      return ceil_i(static_cast<float>((air + offset) * 10) / static_cast<float>(max_air));
    };
    const int full_b = bubble(-2);
    const int popping = bubble(0);
    const int delay = (air != 0 && i.under_water) ? 1 : 0;
    const int empty_b = 10 - bubble(delay);
    if (!i.under_water) self.last_bubble_pop_sound = 0;
    for (int b = 1; b <= 10; ++b) {
      const int x = x_right - (b - 1) * 8 - 9;
      if (b <= full_b) {
        out.push_back(sprite_draw("hud/air", x, y, 9, 9));
      } else if (full_b != popping && b == popping && i.under_water) {
        out.push_back(sprite_draw("hud/air_bursting", x, y, 9, 9));
        if (self.last_bubble_pop_sound != b) {
          const float volume = 0.5F + 0.1F * static_cast<float>(std::max(empty_b - 3 + 1, 0));
          const float pitch = 1.0F + 0.1F * static_cast<float>(std::max(empty_b - 5 + 1, 0));
          self.bubble_pop_sound = std::pair{volume, pitch};
          self.last_bubble_pop_sound = b;
        }
      } else if (b > 10 - empty_b) {
        const int wobble = (empty_b == 10 && i.tick % 2 == 0) ? next(2) : 0;
        out.push_back(sprite_draw("hud/air_empty", x, y + wobble, 9, 9));
      }
    }
  }
  return out;
}

}  // namespace facile::ui::hud
