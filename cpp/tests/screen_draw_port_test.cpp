#include "facile/ui/screen_draw.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool near(float a, float b) { return std::abs(a - b) < 1.0e-5F; }

int require(bool ok, const char* msg) {
  if (!ok) {
    std::cerr << msg << "\n";
    return 1;
  }
  return 0;
}

} // namespace

int main() {
  using namespace facile::ui::screen_draw;

  // scroll_offset: mirrors screen_draw.rs button_label_tests::the_offset_follows_the_vanilla_period_and_easing
  {
    const auto at = [](std::int64_t ms) { return scroll_offset(8, ms); };
    const std::array<std::int32_t, 5> got{at(0), at(1000), at(2000), at(3000), at(4000)};
    const std::array<std::int32_t, 5> want{8, 4, 0, 3, 8};
    if (got != want) {
      std::cerr << "scroll_offset 8px period\n";
      return 1;
    }
    if (scroll_offset(1, 0) != 1 || scroll_offset(1, 1500) != 0) {
      std::cerr << "scroll_offset min period\n";
      return 1;
    }
    const std::array<std::int32_t, 4> got40{scroll_offset(40, 0), scroll_offset(40, 5000),
                                            scroll_offset(40, 10000), scroll_offset(40, 20000)};
    const std::array<std::int32_t, 4> want40{40, 20, 0, 40};
    if (got40 != want40) {
      std::cerr << "scroll_offset 40px period\n";
      return 1;
    }
    for (std::int32_t max = 1; max < 200; ++max) {
      for (std::int64_t ms = 0; ms < 60000; ms += 37) {
        const std::int32_t pos = scroll_offset(max, ms);
        if (pos < 0 || pos > max) {
          std::cerr << "scroll_offset bounds " << max << " " << ms << " " << pos << "\n";
          return 1;
        }
      }
    }
    if (scroll_offset(2, 1500) != 0) {
      std::cerr << "scroll_offset min period at 1.5s\n";
      return 1;
    }
  }

  if (center_left(10, 4) != 8 || center_left(0, 1) != 0) {
    std::cerr << "center_left\n";
    return 1;
  }
  if (!inside({5, 5}, 0, 0, 10, 10) || inside({10, 5}, 0, 0, 10, 10) || inside({-1, 0}, 0, 0, 10, 10)) {
    std::cerr << "inside\n";
    return 1;
  }

  // intersect: ScreenRectangle.intersection semantics from screen_draw.rs
  {
    const auto r = intersect({10, 10, 100, 100}, {50, 50, 300, 300});
    if (r != std::array<std::int32_t, 4>{50, 50, 100, 100}) {
      std::cerr << "intersect overlap\n";
      return 1;
    }
    const auto empty = intersect({10, 10, 20, 20}, {30, 30, 40, 40});
    if (empty != std::array<std::int32_t, 4>{0, 0, 0, 0}) {
      std::cerr << "intersect empty\n";
      return 1;
    }
    const auto screen = intersect({0, 0, 320, 240}, {-50, -50, 500, 500});
    if (screen != std::array<std::int32_t, 4>{0, 0, 320, 240}) {
      std::cerr << "intersect screen clamp\n";
      return 1;
    }
  }

  // Draw builders are deterministic data.
  {
    std::vector<Draw> out;
    fill(out, 5, 1, 2, 9, 0xFF000000u);
    sprite(out, "widget/button", 1, 2, 3, 4);
    blit(out, "textures/gui/foo.png", 1, 2, {3.0F, 4.0F}, 5, 6, {7, 8});
    text(out, Text::literal("hi"), 1, 2, -1, true);
    text(out, Text::literal("invisible"), 1, 2, 0x00FFFFFF, true);
    if (out.size() != 4) {
      std::cerr << "draw builders size\n";
      return 1;
    }
    const auto& f = std::get<DrawFill>(out[0]);
    if (f.x0 != 2 || f.y0 != 1 || f.x1 != 5 || f.y1 != 9) {
      std::cerr << "fill sorts corners\n";
      return 1;
    }
    const auto& b = std::get<DrawBlit>(out[2]);
    if (b.src_w != 5 || b.src_h != 6 || b.tex_w != 7 || b.tex_h != 8 || !near(b.u, 3.0F)) {
      std::cerr << "blit fields\n";
      return 1;
    }
  }

  // UTF-16 helpers mirror ui.rs semantics.
  if (utf16_len("abc") != 3 || utf16_len("\xE2\x82\xAC") != 1) {
    std::cerr << "utf16_len\n";
    return 1;
  }
  // U+1F600 is a surrogate pair in UTF-16.
  if (utf16_len("\xF0\x9F\x98\x80") != 2) {
    std::cerr << "utf16_len surrogate pair\n";
    return 1;
  }
  if (utf16_prefix("abcdef", 3) != "abc") {
    std::cerr << "utf16_prefix ascii\n";
    return 1;
  }
  if (utf16_prefix("\xF0\x9F\x98\x80x", 1) != "") {
    std::cerr << "utf16_prefix does not split surrogate\n";
    return 1;
  }
  if (utf16_prefix("\xF0\x9F\x98\x80x", 2) != "\xF0\x9F\x98\x80") {
    std::cerr << "utf16_prefix keeps whole surrogate pair\n";
    return 1;
  }

  // word_position mirrors ui.rs.
  if (word_position("hello world", -1, 11) != 6 || word_position("hello world", -1, 6) != 0) {
    std::cerr << "word_position back\n";
    return 1;
  }
  if (word_position("hello world", 1, 0) != 6 || word_position("hello world", 1, 6) != 11) {
    std::cerr << "word_position forward\n";
    return 1;
  }

  // TextField deterministic state machine (monospace width = 1 per char for simplicity).
  {
    const WidthFn w1 = [](std::string_view s) { return static_cast<std::int32_t>(utf16_len(s)); };
    auto f = TextField::make(0, 0, 20, 10);
    f.max_length = 8;
    f.set_value(w1, "hello");
    if (f.value != "hello" || f.cursor != 5 || f.highlight != 5) {
      std::cerr << "TextField set_value\n";
      return 1;
    }
    if (!f.insert_text(w1, " world")) {
      // " world" filtered and capped to max_length.
    }
    if (f.value != "hello wo" || utf16_len(f.value) > f.max_length) {
      std::cerr << "TextField insert capped: " << f.value << "\n";
      return 1;
    }
    f.set_value(w1, "abcdef");
    f.move_cursor_to(w1, 3, false);
    f.delete_chars(w1, 1);
    if (f.value != "abcef" || f.cursor != 3) {
      std::cerr << "TextField delete forward\n";
      return 1;
    }
    f.delete_chars(w1, -1);
    if (f.value != "abef" || f.cursor != 2) {
      std::cerr << "TextField delete back\n";
      return 1;
    }
    f.max_length = 32;
    f.set_value(w1, "hello world");
    f.move_cursor_to(w1, 11, false);
    f.move_cursor_to(w1, f.word_pos(-1, f.cursor), true);
    if (f.selected_text() != "world") {
      std::cerr << "TextField select word back: " << f.selected_text() << "\n";
      return 1;
    }
    if (!f.insert_text(w1, "C++")) {
      std::cerr << "TextField replace selection\n";
      return 1;
    }
    if (f.value != "hello C++") {
      std::cerr << "TextField replaced value: " << f.value << "\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
