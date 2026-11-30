#include "facile/ui/layout.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using facile::ui::layout::DrawQuad;
using facile::ui::layout::NineSlice;
using facile::ui::layout::RectUv;
using facile::ui::layout::Scroll;

namespace {

bool near(float a, float b, float eps = 1.0e-5F) { return std::abs(a - b) <= eps; }
bool near_d(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

bool check(bool cond, const char* name) {
  if (!cond) std::cerr << "ui_layout_port_test: " << name << "\n";
  return cond;
}

RectUv sprite(std::uint32_t w, std::uint32_t h) { return RectUv{0.0F, 0.0F, 1.0F, 1.0F, w, h}; }

bool quad_eq(const DrawQuad& q, std::array<float, 4> dst, std::array<float, 4> uv) {
  return near(q.x, dst[0]) && near(q.y, dst[1]) && near(q.x + q.w, dst[2]) && near(q.y + q.h, dst[3]) &&
         near(q.uv.u0, uv[0]) && near(q.uv.v0, uv[1]) && near(q.uv.u1, uv[2]) && near(q.uv.v1, uv[3]);
}

} // namespace

int main() {
  using namespace facile::ui::layout;

  if (!check(near(centered_left(0.0F, 200.0F, 9.0F), 96.0F), "centered 1")) return 1;
  if (!check(near(centered_left(0.0F, 200.0F, 8.0F), 96.0F), "centered 2")) return 1;
  if (!check(near(centered_left(10.0F, 196.0F, 9.0F), 104.0F), "centered 3")) return 1;
  if (!check(near(centered_left(2.0F, 196.0F, 7.0F), 97.0F), "centered 4")) return 1;

  {
    const double overflow = 40.0;
    if (!check(near_d(scroll_offset(overflow, 0), 40.0), "scroll 0")) return 1;
    if (!check(near_d(scroll_offset(overflow, 10000), 0.0), "scroll 10s")) return 1;
    if (!check(near_d(scroll_offset(overflow, 20000), 40.0), "scroll 20s")) return 1;
    if (!check(near_d(scroll_offset(1.0, 1500), 0.0), "scroll 1px mid")) return 1;
    if (!check(near_d(scroll_offset(1.0, 0), 1.0), "scroll 1px start")) return 1;
    for (std::int64_t ms = 0; ms < 40000; ++ms) {
      const double o = scroll_offset(overflow, ms);
      if (o < -1e-9 || o > 40.0 + 1e-9) {
        std::cerr << "scroll out of range at " << ms << ": " << o << "\n";
        return 1;
      }
    }
  }

  if (!check(near(scrolled_left(10.0F, 40.0F, 0), -30.0F), "scrolled left 0")) return 1;
  if (!check(near(scrolled_left(10.0F, 40.0F, 10000), 10.0F), "scrolled left 10s")) return 1;
  {
    const float offset = static_cast<float>(static_cast<std::int32_t>(scroll_offset(40.0, 1000)));
    if (!check(offset > 0.0F, "scrolled fractional offset")) return 1;
    if (!check(near(scrolled_left(10.0F, 40.0F, 1000), 10.0F - offset), "scrolled left fractional")) return 1;
  }

  {
    const auto t = scrollbar_thumb(0.0F, 100.0F, 400.0F, 0.0F);
    if (!check(t.has_value() && near(t->first, 0.0F) && near(t->second, 32.0F), "thumb start")) return 1;
  }
  if (!check(!scrollbar_thumb(0.0F, 100.0F, 90.0F, 0.0F).has_value(), "thumb no scroll")) return 1;

  {
    const float top = 0.0F, bottom = 100.0F, content = 400.0F;
    Scroll s;
    if (!check(!s.press({50.0F, 10.0F}, 100.0F, top, bottom, content), "scroll press miss")) return 1;
    if (!check(s.press({103.0F, 10.0F}, 100.0F, top, bottom, content), "scroll press hit")) return 1;
    s.drag(20.0F, top, bottom, content);
    if (!check(near(s.amount, 10.0F * 300.0F / 68.0F, 1e-3F), "scroll drag")) return 1;
    s.drag(150.0F, top, bottom, content);
    if (!check(near(s.amount, 300.0F), "scroll drag bottom")) return 1;
    s.drag(-5.0F, top, bottom, content);
    if (!check(near(s.amount, 0.0F), "scroll drag top")) return 1;
    s.release();
    s.drag(50.0F, top, bottom, content);
    if (!check(near(s.amount, 0.0F), "scroll released")) return 1;
    if (!check(!s.press({103.0F, 10.0F}, 100.0F, top, bottom, 90.0F), "scroll no content")) return 1;
    s.wheel(-2.0F, 18.0F, top, bottom, content);
    if (!check(near(s.amount, 36.0F), "scroll wheel")) return 1;
  }

  if (!check(near(slider_value(0.0F, 100.0F, 4.0F), 0.0F), "slider 0")) return 1;
  if (!check(near(slider_value(0.0F, 100.0F, 96.0F), 1.0F), "slider 1")) return 1;
  if (!check(near(slider_value(0.0F, 100.0F, 50.0F), 0.5F), "slider mid")) return 1;

  {
    auto [track, handle] = slider_sprites(true, true, false);
    if (!check(std::string(track) == "gui/sprites/widget/slider" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle_highlighted",
               "slider hover")) return 1;
  }
  {
    auto [track, handle] = slider_sprites(true, true, true);
    if (!check(std::string(track) == "gui/sprites/widget/slider" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle_highlighted",
               "slider drag")) return 1;
  }
  {
    auto [track, handle] = slider_sprites_ext(false, true, true, false, false);
    if (!check(std::string(track) == "gui/sprites/widget/slider_highlighted" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle",
               "slider focused no change")) return 1;
  }
  {
    auto [track, handle] = slider_sprites_ext(false, true, true, true, false);
    if (!check(std::string(track) == "gui/sprites/widget/slider" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle_highlighted",
               "slider focused change")) return 1;
  }
  {
    auto [track, _] = slider_sprites_ext(true, true, true, false, true);
    if (!check(std::string(track) == "gui/sprites/widget/slider", "slider focused drag")) return 1;
  }
  {
    auto [track, handle] = slider_sprites(false, true, false);
    if (!check(std::string(track) == "gui/sprites/widget/slider" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle",
               "slider idle")) return 1;
  }
  {
    auto [track, handle] = slider_sprites_ext(true, false, true, true, true);
    if (!check(std::string(track) == "gui/sprites/widget/slider" &&
                   std::string(handle) == "gui/sprites/widget/slider_handle",
               "slider inactive")) return 1;
  }

  {
    const auto p = focused_tooltip_position({320, 240}, {7, 160, 98, 20}, {170, 40});
    if (!check(p.first == 10 && p.second == 184, "focused tooltip")) return 1;
  }
  {
    const auto p = focused_tooltip_position({320, 240}, {7, 160, 98, 20}, {170, 53});
    if (!check(p.first == 10 && p.second == 184, "focused tooltip fit")) return 1;
  }
  {
    const auto p = focused_tooltip_position({320, 240}, {7, 160, 98, 20}, {170, 54});
    if (!check(p.first == 10 && p.second == 102, "focused tooltip above")) return 1;
  }
  {
    const auto p = focused_tooltip_position({320, 240}, {250, 100, 60, 20}, {170, 40});
    if (!check(p.first == 137 && p.second == 124, "focused tooltip right")) return 1;
  }
  {
    const auto p = focused_tooltip_position({120, 240}, {7, 160, 98, 20}, {170, 40});
    if (!check(p.first == 4 && p.second == 184, "focused tooltip clamp")) return 1;
  }

  {
    const auto p = tooltip_under_position({427.0F, 240.0F}, {100.0F, 100.0F, 150.0F, 20.0F}, {80.0F, 10.0F});
    if (!check(near(p.first, 104.0F) && near(p.second, 125.0F), "tooltip under")) return 1;
  }
  {
    const auto p = tooltip_under_position({427.0F, 240.0F}, {400.0F, 100.0F, 20.0F, 20.0F}, {80.0F, 10.0F});
    if (!check(near(p.first, 343.0F) && near(p.second, 125.0F), "tooltip under right")) return 1;
  }
  {
    const auto p = tooltip_under_position({427.0F, 240.0F}, {100.0F, 215.0F, 150.0F, 20.0F}, {80.0F, 10.0F});
    if (!check(near(p.first, 104.0F) && near(p.second, 200.0F), "tooltip under above")) return 1;
  }

  {
    const std::pair<std::int32_t, std::int32_t> screen{427, 240};
    const std::array<std::int32_t, 4> widget{100, 100, 150, 20};
    const std::pair<std::int32_t, std::int32_t> size{80, 10};
    auto p = menu_tooltip_position(screen, {100, 100}, widget, size);
    if (!check(p.first == 112 && p.second == 118, "menu tooltip top")) return 1;
    p = menu_tooltip_position(screen, {400, 100}, widget, size);
    if (!check(p.first == 308 && p.second == 118, "menu tooltip right")) return 1;
    p = menu_tooltip_position(screen, {100, 110}, widget, size);
    if (!check(p.first == 112 && p.second == 122, "menu tooltip middle")) return 1;
    p = menu_tooltip_position(screen, {100, 117}, widget, size);
    if (!check(p.first == 112 && p.second == 125, "menu tooltip far")) return 1;
    p = menu_tooltip_position(screen, {100, 200}, {100, 200, 150, 20}, size);
    if (!check(p.first == 112 && p.second == 180, "menu tooltip above")) return 1;
  }

  if (!check(utf16_len("ab😀") == 4, "utf16 len")) return 1;
  if (!check(utf16_prefix("ab😀", 3) == "ab", "utf16 prefix split")) return 1;
  if (!check(utf16_prefix("ab😀", 4) == "ab😀", "utf16 prefix fit")) return 1;
  if (!check(char_len("hello") == 5, "char len ascii")) return 1;
  if (!check(char_len("é§x") == 3, "char len utf8")) return 1;

  if (!check(word_position("hello world", -1, 11) == 6, "word back")) return 1;
  if (!check(word_position("hello world", -1, 6) == 0, "word back start")) return 1;
  if (!check(word_position("hello   world", -1, 13) == 8, "word back spaces")) return 1;
  if (!check(word_position("hello   world", 1, 5) == 8, "word forward spaces")) return 1;
  if (!check(word_position("hello world", -1, 8) == 6, "word back inside")) return 1;
  if (!check(word_position("hello world", 1, 2) == 6, "word forward inside")) return 1;
  if (!check(word_position("hello", -1, 0) == 0, "word back edge")) return 1;
  if (!check(word_position("hello", 1, 5) == 5, "word forward edge")) return 1;
  if (!check(word_position("hi", -1, 99) == 0, "word back past")) return 1;
  if (!check(word_position("hi", 1, 99) == 2, "word forward past")) return 1;

  if (!check(multiline_word_position("one\ntwo", -1, 7) == 4, "mword newline back")) return 1;
  if (!check(multiline_word_position("one\n", -1, 4) == 0, "mword end")) return 1;
  if (!check(multiline_word_position("a b", -1, 3) == 0, "mword a b")) return 1;
  if (!check(multiline_word_position("one\n\ntwo", 1, 0) == 5, "mword forward")) return 1;
  if (!check(multiline_word_position(std::string("one\u00A0two"), 1, 0) == 7, "mword nbsp")) return 1;
  if (!check(multiline_word_position("", -1, 0) == 0, "mword empty")) return 1;

  {
    std::string v = "stone bricks";
    if (!check(delete_words(v, -1) && v == "stone ", "delete word 1")) return 1;
    if (!check(delete_words(v, -1) && v.empty(), "delete word 2")) return 1;
    if (!check(!delete_words(v, -1), "delete word empty")) return 1;
    v = "a é§x";
    if (!check(delete_words(v, -1) && v == "a ", "delete word utf8")) return 1;
    v = "stone";
    if (!check(!delete_words(v, 1) && v == "stone", "delete word forward")) return 1;
  }

  {
    auto ns = parse_nine_slice_json(
        R"({"gui":{"scaling":{"type":"nine_slice","width":20,"height":20,"border":12}}})");
    if (!check(!ns.has_value(), "nine slice invalid border")) return 1;
    ns = parse_nine_slice_json(
        R"({"gui":{"scaling":{"type":"nine_slice","width":20,"height":20,"border":9}}})");
    if (!check(ns.has_value() && ns->border == std::array<std::uint32_t, 4>{9, 9, 9, 9}, "nine slice valid border")) return 1;
  }

  {
    std::vector<DrawQuad> q;
    tile_layout(q, sprite(32, 2), {32.0F, 2.0F}, {0.0F, 0.0F, 32.0F, 2.0F}, {0.0F, 5.0F, 40.0F, 2.0F}, 0xFFFFFFFFu);
    if (!check(q.size() == 2, "tile size")) return 1;
    if (!check(quad_eq(q[0], {0.0F, 5.0F, 32.0F, 7.0F}, {0.0F, 0.0F, 1.0F, 1.0F}), "tile 0")) return 1;
    if (!check(quad_eq(q[1], {32.0F, 5.0F, 40.0F, 7.0F}, {0.0F, 0.0F, 0.25F, 1.0F}), "tile 1")) return 1;
  }

  {
    auto n = parse_nine_slice_json(
        R"({"gui":{"scaling":{"type":"nine_slice","width":200,"height":20,"border":{"left":20,"top":4,"right":20,"bottom":4}}}})");
    if (!check(n.has_value(), "nine slice parsed")) return 1;
    std::vector<DrawQuad> q;
    draw_nine_slice_layout(q, sprite(400, 40), *n, {10.0F, 5.0F, 150.0F, 20.0F}, 0xFFFFFFFFu);
    if (!check(q.size() == 3, "nine slice full height count")) return 1;
    if (!check(quad_eq(q[0], {10.0F, 5.0F, 30.0F, 25.0F}, {0.0F, 0.0F, 0.1F, 1.0F}), "nine slice left")) return 1;
    if (!check(quad_eq(q[1], {30.0F, 5.0F, 140.0F, 25.0F}, {0.1F, 0.0F, 0.65F, 1.0F}), "nine slice mid")) return 1;
    if (!check(quad_eq(q[2], {140.0F, 5.0F, 160.0F, 25.0F}, {0.9F, 0.0F, 1.0F, 1.0F}), "nine slice right")) return 1;
  }

  {
    auto n = parse_nine_slice_json(
        R"({"gui":{"scaling":{"type":"nine_slice","width":100,"height":100,"border":12,"stretch_inner":true}}})");
    if (!check(n.has_value(), "stretch parsed")) return 1;
    std::vector<DrawQuad> q;
    draw_nine_slice_layout(q, sprite(200, 200), *n, {0.0F, 0.0F, 300.0F, 40.0F}, 0xFFFFFFFFu);
    if (!check(q.size() == 9, "stretch count")) return 1;
    if (!check(quad_eq(q[0], {0.0F, 0.0F, 12.0F, 12.0F}, {0.0F, 0.0F, 0.12F, 0.12F}), "stretch tl")) return 1;
    if (!check(quad_eq(q[7], {12.0F, 12.0F, 288.0F, 28.0F}, {0.12F, 0.12F, 0.88F, 0.88F}), "stretch center")) return 1;
    if (!check(quad_eq(q[5], {288.0F, 28.0F, 300.0F, 40.0F}, {0.88F, 0.88F, 1.0F, 1.0F}), "stretch br")) return 1;
  }

  {
    NineSlice n{50, 50, {10, 10, 10, 10}, false};
    std::vector<DrawQuad> q;
    draw_nine_slice_layout(q, sprite(100, 100), n, {4.0F, 4.0F, 50.0F, 50.0F}, 0xFFFFFFFFu);
    if (!check(q.size() == 1, "same size count")) return 1;
    if (!check(quad_eq(q[0], {4.0F, 4.0F, 54.0F, 54.0F}, {0.0F, 0.0F, 1.0F, 1.0F}), "same size quad")) return 1;
  }

  {
    NineSlice n{20, 20, {8, 8, 8, 8}, true};
    std::vector<DrawQuad> q;
    draw_nine_slice_layout(q, sprite(20, 20), n, {0.0F, 0.0F, 9.0F, 30.0F}, 0xFFFFFFFFu);
    if (!check(q.size() >= 3, "shrink count")) return 1;
    if (!check(quad_eq(q[0], {0.0F, 0.0F, 4.0F, 8.0F}, {0.0F, 0.0F, 0.2F, 0.4F}), "shrink tl")) return 1;
    if (!check(quad_eq(q[2], {5.0F, 0.0F, 9.0F, 8.0F}, {0.8F, 0.0F, 1.0F, 0.4F}), "shrink tr")) return 1;
  }

  std::cout << "ok\n";
  return 0;
}
