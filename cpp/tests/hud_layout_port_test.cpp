#include "facile/ui/hud_layout.hpp"

#include <cmath>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

bool close(float a, float b) { return std::fabs(a - b) < 1e-5f; }

}  // namespace

int main() {
  using namespace facile::ui::hud;

  // pose_apply: translate then scale, same order as JOML Matrix3x2f.
  Pose m = kIdentity;
  pose_apply(m, PoseOpTranslate{2.0F, 3.0F});
  pose_apply(m, PoseOpScale{4.0F, 5.0F});
  if (!close(m[0], 4.0F) || !close(m[1], 0.0F) || !close(m[2], 0.0F) || !close(m[3], 5.0F) ||
      !close(m[4], 2.0F) || !close(m[5], 3.0F)) {
    std::cerr << "pose_apply\n";
    return 1;
  }

  if (blend_pipeline(Blend::Textured) != "pipeline/gui_textured" ||
      blend_pipeline(Blend::Vignette) != "pipeline/vignette" ||
      blend_pipeline(Blend::Nausea) != "pipeline/gui_nausea_overlay" ||
      blend_pipeline(Blend::Crosshair) != "pipeline/crosshair") {
    std::cerr << "blend_pipeline\n";
    return 1;
  }

  // Math helpers: floor/ceil/as8/white/argb/multiply/lerp_discrete/hsv_to_argb.
  if (floor_i(1.9F) != 1 || floor_i(-0.1F) != -1 || ceil_i(1.1F) != 2 || ceil_i(-0.1F) != 0) {
    std::cerr << "floor/ceil\n";
    return 1;
  }
  if (as8(1.0F) != 255u || white(0.5F) != 0x7FFFFFFFu) {
    std::cerr << "as8/white\n";
    return 1;
  }
  if (argb(1, 2, 3, 4) != 0x01020304u) {
    std::cerr << "argb\n";
    return 1;
  }
  if (multiply(kWhite, 0x11223344u) != 0x11223344u ||
      multiply(0x11223344u, kWhite) != 0x11223344u) {
    std::cerr << "multiply identity\n";
    return 1;
  }
  if (lerp_discrete(0.0F, 0, 182) != 0 || lerp_discrete(1.0F, 0, 182) != 182) {
    std::cerr << "lerp_discrete\n";
    return 1;
  }
  if (hsv_to_argb(0.0F, 1.0F, 1.0F, 255u) != 0xFFFF0000u) {
    std::cerr << "hsv_to_argb\n";
    return 1;
  }
  if (background_color(true, 0.5, 0.25F) != color_from_float(0.25F, 0.0F, 0.0F, 0.0F) ||
      background_color(false, 0.5, 0.25F) != color_from_float(0.5F, 0.0F, 0.0F, 0.0F)) {
    std::cerr << "background_color\n";
    return 1;
  }

  // fill sorts corners; draws_top ignores push/pop and returns min top.
  auto f = fill(10, 20, 0, 5, 0xFF000000u);
  const auto* fd = std::get_if<GuiDrawFill>(&f);
  if (!fd || fd->x0 != 0 || fd->y0 != 5 || fd->x1 != 10 || fd->y1 != 20) {
    std::cerr << "fill\n";
    return 1;
  }
  std::vector<GuiDraw> top_draws{GuiDrawPush{{}}, sprite_draw("s", 0, 12, 1, 1),
                                 GuiDrawFill{0, 4, 1, 5, 0}, GuiDrawPop{}};
  if (draws_top(top_draws) != std::optional<int>(4)) {
    std::cerr << "draws_top\n";
    return 1;
  }

  // Hotbar: base, selection, no offhand/attack, items only for present slots.
  HotbarInputs hi{};
  hi.selected = 3;
  hi.right_handed = true;
  hi.offhand = false;
  hi.slots[0] = 0.0F;
  hi.slots[8] = 1.0F;
  auto hb = hotbar(427, 240, hi);
  if (hb.size() != 4) {  // hotbar, selection, slot0 item, slot8 item
    std::cerr << "hotbar size " << hb.size() << "\n";
    return 1;
  }
  const auto* base = std::get_if<GuiDrawSprite>(&hb[0]);
  const auto* sel = std::get_if<GuiDrawSprite>(&hb[1]);
  if (!base || base->sprite != "hud/hotbar" || base->x != 427 / 2 - 91 || base->y != 240 - 22) {
    std::cerr << "hotbar base\n";
    return 1;
  }
  if (!sel || sel->sprite != "hud/hotbar_selection" || sel->x != 427 / 2 - 91 - 1 + 3 * 20 ||
      sel->y != 240 - 22 - 1) {
    std::cerr << "hotbar selection\n";
    return 1;
  }
  const auto* item0 = std::get_if<GuiDrawItem>(&hb[2]);
  const auto* item8 = std::get_if<GuiDrawItem>(&hb[3]);
  if (!item0 || item0->slot != 0u || item0->x != 427 / 2 - 90 + 2 || item0->y != 240 - 16 - 3) {
    std::cerr << "hotbar item0\n";
    return 1;
  }
  if (!item8 || item8->slot != 8u || !close(item8->scale[0], 1.0F / 1.2F) ||
      !close(item8->scale[1], 1.1F)) {
    std::cerr << "hotbar pop\n";
    return 1;
  }

  // Crosshair: full indicator and progress, crosshair blend applied.
  if (!full_attack_indicator(1.0F, 6.0F, std::optional<bool>(true)) ||
      full_attack_indicator(1.0F, 5.0F, std::optional<bool>(true)) ||
      full_attack_indicator(0.9F, 6.0F, std::optional<bool>(true)) ||
      full_attack_indicator(1.0F, 6.0F, std::optional<bool>(false))) {
    std::cerr << "full_attack_indicator\n";
    return 1;
  }
  auto ch = crosshair(100, 100, std::optional<float>(1.0F), true);
  if (ch.size() != 2) { std::cerr << "crosshair size\n"; return 1; }
  const auto* ch0 = std::get_if<GuiDrawSprite>(&ch[0]);
  const auto* ch1 = std::get_if<GuiDrawSprite>(&ch[1]);
  if (!ch0 || ch0->blend != Blend::Crosshair || !ch1 ||
      ch1->sprite != "hud/crosshair_attack_indicator_full" || ch1->blend != Blend::Crosshair) {
    std::cerr << "crosshair blend\n";
    return 1;
  }

  // Experience: bar + level outline + level number.
  int w_calls = 0;
  auto width = [&](std::string_view s) { w_calls++; return static_cast<int>(s.size()) * 6; };
  auto xp = experience(200, 100, 0.5F, 7, true, width);
  bool has_bar = false, has_prog = false, has_num = false;
  for (const auto& d : xp) {
    if (const auto* s = std::get_if<GuiDrawSprite>(&d)) {
      has_bar |= s->sprite == "hud/experience_bar_background";
      has_prog |= s->sprite == "hud/experience_bar_progress";
    }
    if (const auto* t = std::get_if<GuiDrawText>(&d)) {
      has_num |= t->text.plain() == "7" && t->color == 0xFF80FF20u;
    }
  }
  if (!has_bar || !has_prog || !has_num || w_calls < 1) {
    std::cerr << "experience\n";
    return 1;
  }

  // Vehicle hearts.
  if (vehicle_max_hearts(30.0F) != 15 || vehicle_max_hearts(20.0F) != 10 ||
      vehicle_max_hearts(1.0F) != 0) {
    std::cerr << "vehicle_max_hearts\n";
    return 1;
  }
  auto vh = vehicle_health(200, 100, 3, 5.0F);
  int containers = 0, fulls = 0, halves = 0;
  for (const auto& d : vh) {
    if (const auto* s = std::get_if<GuiDrawSprite>(&d)) {
      containers += s->sprite == "hud/heart/vehicle_container";
      fulls += s->sprite == "hud/heart/vehicle_full";
      halves += s->sprite == "hud/heart/vehicle_half";
    }
  }
  if (containers != 3 || fulls != 2 || halves != 1) {
    std::cerr << "vehicle_health " << containers << " " << fulls << " " << halves << "\n";
    return 1;
  }

  // Heart sprite selection: table index by hardcore/half/blink.
  if (heart_sprite(std::nullopt, false, false, false, false) != "hud/heart/container" ||
      heart_sprite(HeartKind::Normal, false, true, true, true) != "hud/heart/hardcore_half_blinking" ||
      heart_sprite(HeartKind::Poisoned, true, false, false, false) != "hud/heart/absorbing_full" ||
      heart_sprite(HeartKind::Frozen, false, false, true, false) != "hud/heart/frozen_half") {
    std::cerr << "heart_sprite\n";
    return 1;
  }

  // Health layout: damage blink sets blink time, bubble pop sound reported.
  HealthHud hh{};
  HealthInputs in{};
  in.tick = 10;
  in.millis = 1000;
  in.health = 10.0F;
  in.max_health = 20.0F;
  in.absorption = 0.0F;
  in.armor = 0;
  in.food = 20;
  in.saturation = 5.0F;
  in.kind = HeartKind::Normal;
  in.hardcore = false;
  in.damage_cooldown = true;
  in.air = 300;
  in.max_air = 300;
  in.under_water = false;
  in.vehicle_hearts = 0;
  hh.last_health = 12;
  hh.display_health = 12;
  hh.last_health_time = 0;
  auto hd = health_layout(hh, in, 427, 240);
  if (hh.health_blink_time != 30) { std::cerr << "blink time " << hh.health_blink_time << "\n"; return 1; }
  if (hd.empty()) { std::cerr << "health draws empty\n"; return 1; }

  // Bubble pop sound.
  HealthHud hbub{};
  HealthInputs air_in{};
  air_in.tick = 5;
  air_in.millis = 5000;
  air_in.health = 20.0F; air_in.max_health = 20.0F;
  air_in.food = 20; air_in.saturation = 5.0F;
  air_in.air = 1; air_in.max_air = 300; air_in.under_water = true;
  hbub.last_health = 20; hbub.display_health = 20; hbub.last_health_time = 0;
  auto ad = health_layout(hbub, air_in, 427, 240);
  (void)ad;
  if (!hbub.bubble_pop_sound.has_value()) { std::cerr << "bubble pop\n"; return 1; }

  std::cout << "ok\n";
  return 0;
}
