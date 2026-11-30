#include "facile/ui/settings_shell.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

int require(bool ok, const char* msg) {
  if (!ok) {
    std::cerr << msg << "\n";
    return 1;
  }
  return 0;
}

} // namespace

int main() {
  using namespace facile::ui::settings_shell;

  // Columns geometry mirrors settings_shell.rs Columns::of.
  {
    const auto c = Columns::of(854.0F, 480.0F);
    if (std::abs(c.side_x - 147.0F) > 0.001F || std::abs(c.side_y - 24.0F) > 0.001F) {
      std::cerr << "cols side\n";
      return 1;
    }
    if (c.plate != std::array<float, 4>{275.0F, 24.0F, 432.0F, 394.0F}) {
      std::cerr << "cols plate\n";
      return 1;
    }
    if (c.dock != std::array<float, 4>{275.0F, 422.0F, 432.0F, 50.0F}) {
      std::cerr << "cols dock\n";
      return 1;
    }
    if (std::abs(c.list_x - 283.0F) > 0.001F) {
      std::cerr << "cols list_x\n";
      return 1;
    }
    if (std::abs(c.list_w - 408.0F) > 0.001F) {
      std::cerr << "cols list_w " << c.list_w << "\n";
      return 1;
    }
    if (std::abs(c.top - 54.0F) > 0.001F || std::abs(c.bottom - 412.0F) > 0.001F) {
      std::cerr << "cols top/bottom " << c.top << " " << c.bottom << "\n";
      return 1;
    }
    if (!c.scrolls()) {
      std::cerr << "cols scrolls\n";
      return 1;
    }
    const auto [tx, tw] = c.track();
    if (std::abs(tx - (283.0F + 408.0F - 10.0F - 112.0F)) > 0.001F || std::abs(tw - 112.0F) > 0.001F) {
      std::cerr << "cols track\n";
      return 1;
    }
    const auto s = c.search();
    if (s != std::array<float, 4>{147.0F, 50.0F, 112.0F, 16.0F}) {
      std::cerr << "cols search\n";
      return 1;
    }
  }

  {
    auto c = Columns::of(854.0F, 480.0F);
    const auto grown = c.with_note_lines(4);
    if (grown.note_lines < 3) {
      std::cerr << "with_note_lines should grow when space allows\n";
      return 1;
    }
    if (!(grown.dock[3] > c.dock[3]) || !(grown.bottom < c.bottom)) {
      std::cerr << "with_note_lines grows dock over plate\n";
      return 1;
    }
  }

  // Lines layout.
  {
    Lines<int, int> lines;
    lines.page(1);
    lines.group(1, "G", {10, 11});
    lines.titled(1, {12});
    const auto [out, content] = lines.finish();
    if (out.size() != 6) {
      std::cerr << "lines size " << out.size() << "\n";
      return 1;
    }
    if (out[0].setting.has_value() || !out[0].group.has_value() == false) {
      // page line
    }
    if (out[0].h() != kPageRowH) {
      std::cerr << "page row height\n";
      return 1;
    }
    if (!out[1].group.has_value() || out[1].h() != kGroupRowH) {
      std::cerr << "group row\n";
      return 1;
    }
    if (!out[2].setting.has_value() || *out[2].setting != 10 || out[2].h() != kRowH) {
      std::cerr << "setting row\n";
      return 1;
    }
    if (!(content > 0.0F)) {
      std::cerr << "content height\n";
      return 1;
    }
  }

  // tab_step
  if (tab_step(4, std::nullopt, false) != 0 || tab_step(4, std::nullopt, true) != 3) {
    std::cerr << "tab_step none\n";
    return 1;
  }
  if (tab_step(4, 1, false) != 2 || tab_step(4, 0, true) != 3 || tab_step(4, 3, false) != 0) {
    std::cerr << "tab_step wrap\n";
    return 1;
  }

  // slider_step
  {
    if (std::abs(slider_step(0.5F, 10u, 100.0F, true) - 0.6F) > 0.001F) {
      std::cerr << "slider_step stepped forward\n";
      return 1;
    }
    if (std::abs(slider_step(0.0F, 10u, 100.0F, false) - 0.0F) > 0.001F) {
      std::cerr << "slider_step clamp low\n";
      return 1;
    }
    const float smooth = slider_step(0.5F, std::nullopt, 108.0F, true);
    if (!(smooth > 0.5F && smooth <= 1.0F)) {
      std::cerr << "slider_step smooth\n";
      return 1;
    }
  }

  // name_and_value
  {
    const auto [n, v] = name_and_value("Render Distance: 12 chunks");
    if (n != "Render Distance" || !v.has_value() || *v != "12 chunks") {
      std::cerr << "name_and_value default\n";
      return 1;
    }
    const auto [n2, v2] = name_and_value("Fullscreen");
    if (n2 != "Fullscreen" || v2.has_value()) {
      std::cerr << "name_and_value no sep\n";
      return 1;
    }
    const auto [n3, v3] = name_and_value("Render Distance: 12 chunks", "no-format-placeholders");
    if (n3 != "Render Distance" || !v3.has_value() || *v3 != "12 chunks") {
      std::cerr << "name_and_value fallback format\n";
      return 1;
    }
  }

  // reach
  {
    const auto cols = Columns::of(854.0F, 480.0F);
    std::vector<std::tuple<int, float, bool>> rows;
    for (int i = 0; i < 30; ++i) rows.push_back({i, cols.top + static_cast<float>(i) * kRowH, true});
    const auto [lo, hi] = reach(rows, cols, false);
    if (lo != 0 || hi != rows.size()) {
      std::cerr << "reach far\n";
      return 1;
    }
    const auto [nlo, nhi] = reach(rows, cols, true);
    if (!(nlo <= nhi && nhi <= rows.size())) {
      std::cerr << "reach near bounds\n";
      return 1;
    }
  }

  // scroll_into_view
  {
    const auto cols = Columns::of(854.0F, 480.0F);
    Scroll s;
    s.amount = 0.0F;
    scroll_into_view(s, {0.0F, cols.bottom + 10.0F, 0.0F, kRowH}, cols, 1000.0F);
    if (!(s.amount > 0.0F)) {
      std::cerr << "scroll_into_view down\n";
      return 1;
    }
    const float before = s.amount;
    scroll_into_view(s, {0.0F, cols.top - 10.0F, 0.0F, kRowH}, cols, 1000.0F);
    if (!(s.amount < before)) {
      std::cerr << "scroll_into_view up\n";
      return 1;
    }
  }

  // cut_off
  if (cut_off("hello  ") != "hello\xE2\x80\xA6") {
    std::cerr << "cut_off\n";
    return 1;
  }

  // stamp_of is deterministic and input-sensitive.
  {
    const auto a = stamp_of("abc");
    const auto b = stamp_of("abc");
    const auto c = stamp_of("abcd");
    if (a != b || a == c) {
      std::cerr << "stamp_of\n";
      return 1;
    }
  }

  // changes_settings
  {
    std::vector<Output> none{OutputEvent{EventKind::ButtonClick}};
    if (changes_settings(none)) {
      std::cerr << "changes_settings click\n";
      return 1;
    }
    std::vector<Output> changed{OutputEvent{EventKind::Changed}};
    if (!changes_settings(changed)) {
      std::cerr << "changes_settings changed\n";
      return 1;
    }
    std::vector<Output> drag{OutputEvent{EventKind::SliderDrag}};
    if (!changes_settings(drag)) {
      std::cerr << "changes_settings drag\n";
      return 1;
    }
    std::vector<Output> bind{OutputBind{Capture{CaptureKind::Key, "jump"}}};
    if (!changes_settings(bind)) {
      std::cerr << "changes_settings bind\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
