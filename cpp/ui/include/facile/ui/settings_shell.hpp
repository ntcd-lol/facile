#pragma once

// Deterministic settings-shell logic ported from
// crates/horizon-client-render/src/settings_shell.rs. This module keeps the
// pure layout/data/state helpers that can be tested without the full render,
// widget, font, and gamepad runtime.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace facile::ui::settings_shell {

inline constexpr std::size_t kNoteLines = 2;
inline constexpr float kNoteLineH = 10.0F;
inline constexpr float kDockInset = 12.0F;
inline constexpr float kDockNameY = 8.0F;
inline constexpr float kCostSquare = 4.0F;
inline constexpr float kCostSquareY = 10.0F;
inline constexpr float kCostNameX = 8.0F;
inline constexpr float kCostLineSlack = 32.0F;
inline constexpr float kMinListH = 60.0F;
inline constexpr float kPageStep = 18.0F;
inline constexpr float kFootGap = 4.0F;
inline constexpr float kScrollRate = 18.0F;

inline constexpr float kTitled = 300.0F;
inline constexpr float kRowH = 20.0F;
inline constexpr float kGroupRowH = 14.0F;
inline constexpr float kPageRowH = 16.0F;
inline constexpr float kGroupGap = 10.0F;
inline constexpr float kPageGap = 6.0F;
inline constexpr float kControlW = 112.0F;
inline constexpr float kControlH = 16.0F;
inline constexpr float kSearchH = 16.0F;
inline constexpr float kScrollerW = 6.0F;
inline constexpr float kDockH = 50.0F;
inline constexpr float kButtonH = 20.0F;
inline constexpr float kInset = 10.0F;

struct Columns {
  float side_x = 0.0F;
  float side_y = 0.0F;
  std::array<float, 4> plate{};
  std::array<float, 4> dock{};
  float list_x = 0.0F;
  float list_w = 0.0F;
  float top = 0.0F;
  float bottom = 0.0F;
  std::size_t note_lines = kNoteLines;

  [[nodiscard]] static Columns of(float w, float h) {
    const float side_w = kControlW;
    const float gap = w >= 560.0F ? 16.0F : 8.0F;
    const float pw = std::floor((std::min)(w - 16.0F - side_w - gap, 432.0F));
    const float side_x = std::floor((w - side_w - gap - pw) / 2.0F);
    const float px = side_x + side_w + gap;
    const float side_y = h >= kTitled ? 24.0F : 8.0F;
    const std::array<float, 4> dock{px, h - 8.0F - kDockH, pw, kDockH};
    const std::array<float, 4> plate{px, side_y, pw, dock[1] - 4.0F - side_y};
    const float list_x = px + 8.0F;
    Columns c;
    c.side_x = side_x;
    c.side_y = side_y;
    c.plate = plate;
    c.dock = dock;
    c.list_x = list_x;
    c.list_w = pw - 16.0F - kScrollerW - 2.0F;
    c.top = side_y + 30.0F;
    c.bottom = plate[1] + plate[3] - 6.0F;
    c.note_lines = kNoteLines;
    return c;
  }

  [[nodiscard]] Columns with_note_lines(std::size_t wanted) const {
    Columns c = *this;
    const float spare = (std::max)(0.0F, (c.bottom - c.top - kMinListH) / kNoteLineH);
    const std::size_t grown = (std::min)(wanted > kNoteLines ? wanted - kNoteLines : 0u,
                                       static_cast<std::size_t>(spare));
    const float extra = static_cast<float>(grown) * kNoteLineH;
    c.dock[1] -= extra;
    c.dock[3] += extra;
    c.plate[3] -= extra;
    c.bottom -= extra;
    c.note_lines = kNoteLines + grown;
    return c;
  }

  [[nodiscard]] std::array<float, 4> search() const {
    return {side_x, side_y + 26.0F, kControlW, kSearchH};
  }

  [[nodiscard]] std::array<float, 4> clear() const {
    const auto s = search();
    return {s[0] + s[2] - s[3], s[1], s[3], s[3]};
  }

  [[nodiscard]] bool scrolls() const { return bottom - top >= 40.0F; }
  [[nodiscard]] float bar_x() const { return plate[0] + plate[2] - 8.0F - kScrollerW; }

  [[nodiscard]] std::array<float, 4> page(std::size_t i) const {
    return {side_x, side_y + 56.0F + static_cast<float>(i) * kPageStep, kControlW, 16.0F};
  }

  [[nodiscard]] std::size_t page_room() const {
    const float room = button(1)[1] - kFootGap - page(0)[1];
    return static_cast<std::size_t>((std::max)(0.0F, std::floor(room / kPageStep)));
  }

  [[nodiscard]] std::array<float, 4> button(std::size_t i) const {
    const float foot = dock[1] + dock[3] - kButtonH;
    const float y = i == 0 ? foot : foot - kFootGap - kButtonH;
    return {side_x, y, kControlW, kButtonH};
  }

  [[nodiscard]] std::pair<float, float> track() const {
    const float x = list_x + list_w - kInset - kControlW;
    return {x, kControlW};
  }

  [[nodiscard]] float slider_at(float x) const {
    const auto [tx, tw] = track();
    return std::clamp((x - tx - 5.0F) / (tw - 10.0F), 0.0F, 1.0F);
  }

  [[nodiscard]] std::array<float, 4> row(float y) const { return {list_x, y, list_w, kRowH}; }
};

template <typename P, typename S> struct Line {
  float y = 0.0F;
  P page{};
  std::optional<std::pair<std::string, float>> group;
  std::optional<S> setting;

  [[nodiscard]] float h() const {
    if (setting.has_value()) return kRowH;
    if (group.has_value()) return kGroupRowH;
    return kPageRowH;
  }
};

template <typename P, typename S> struct Lines {
  std::vector<Line<P, S>> lines;
  float y = 0.0F;

  void page(P p) {
    if (!lines.empty()) y += kPageGap;
    lines.push_back(Line<P, S>{y, p, std::nullopt, std::nullopt});
    y += kPageRowH;
  }

  void group(P p, std::string name, std::vector<S> rows) {
    lines.push_back(Line<P, S>{y, p, std::make_pair(std::move(name), static_cast<float>(rows.size()) * kRowH),
                               std::nullopt});
    y += kGroupRowH;
    for (auto& setting : rows) {
      lines.push_back(Line<P, S>{y, p, std::nullopt, std::move(setting)});
      y += kRowH;
    }
    y += kGroupGap;
  }

  void titled(P p, std::vector<S> rows) { group(p, "", std::move(rows)); }

  [[nodiscard]] std::pair<std::vector<Line<P, S>>, float> finish() const {
    return {lines, (std::max)(0.0F, y - kGroupGap)};
  }
};

enum class Part : std::uint8_t { Tab, Shown, Prev, Next };

template <typename P> struct PageList {
  std::vector<std::tuple<P, std::array<float, 4>, Part>> places;
  std::vector<std::pair<std::string, std::array<float, 4>>> headings;
  std::optional<P> lit;
  std::size_t used = 0;
};

struct Scroll {
  float amount = 0.0F;
  std::optional<float> held;

  [[nodiscard]] static float max_amount(float top, float bottom, float content) {
    return (std::max)(0.0F, content - (bottom - top));
  }

  void clamp(float top, float bottom, float content) {
    amount = std::clamp(amount, 0.0F, max_amount(top, bottom, content));
  }

  void wheel(float delta, float rate, float top, float bottom, float content) {
    amount -= delta * rate;
    clamp(top, bottom, content);
  }

  bool press(std::pair<float, float> at, float bar_x, float top, float bottom, float content) {
    const bool over = at.first >= bar_x && at.first <= bar_x + 6.0F && at.second >= top &&
                      at.second < bottom;
    held = (over && max_amount(top, bottom, content) > 0.0F) ? std::optional<float>(at.second)
                                                             : std::nullopt;
    return held.has_value();
  }

  [[nodiscard]] bool is_held() const { return held.has_value(); }

  void drag(float y, float top, float bottom, float content) {
    if (!held.has_value()) return;
    const float last = *held;
    const float maxv = max_amount(top, bottom, content);
    if (y < top) {
      amount = 0.0F;
    } else if (y > bottom) {
      amount = maxv;
    } else {
      const float height = bottom - top;
      const float bar = std::clamp(std::floor(height * height / content), 32.0F, height - 8.0F);
      amount += (y - last) * (std::max)(1.0F, (std::max)(1.0F, maxv) / (height - bar));
    }
    clamp(top, bottom, content);
    held = y;
  }

  void release() { held.reset(); }
};

[[nodiscard]] inline std::string cut_off(std::string_view line) {
  std::string s(line);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\n' || s.back() == '\r')) {
    s.pop_back();
  }
  s += "\xE2\x80\xA6"; // U+2026
  return s;
}

[[nodiscard]] inline std::pair<std::string, std::optional<std::string>> name_and_value(
    std::string_view label, std::string_view format = "%s: %s") {
  std::string sep = ": ";
  const std::size_t first = format.find("%s");
  if (first != std::string::npos) {
    const std::size_t second = format.find("%s", first + 2);
    if (second != std::string::npos) {
      const std::string between = std::string(format.substr(first + 2, second - (first + 2)));
      if (!between.empty() && label.find(between) != std::string::npos) sep = between;
    }
  }
  const std::size_t pos = label.find(sep);
  if (pos == std::string::npos) return {std::string(label), std::nullopt};
  return {std::string(label.substr(0, pos)), std::string(label.substr(pos + sep.size()))};
}

[[nodiscard]] inline float slider_step(float pos, std::optional<std::uint32_t> steps, float width,
                                       bool forward) {
  if (steps.has_value()) {
    const float s = static_cast<float>(*steps);
    const float current = std::round(pos * s);
    const float next = forward ? current + 1.0F : current - 1.0F;
    return std::clamp(next / s, 0.0F, 1.0F);
  }
  const float delta = 1.0F / (std::max)(1.0F, width - 8.0F);
  return forward ? (std::min)(1.0F, pos + delta) : (std::max)(0.0F, pos - delta);
}

template <typename T>
[[nodiscard]] inline std::pair<std::size_t, std::size_t> reach(
    const std::vector<std::tuple<T, float, bool>>& rows, const Columns& cols, bool near) {
  const auto in_view = [&](float y) { return y + kRowH > cols.top && y < cols.bottom; };
  std::optional<std::size_t> first;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (in_view(std::get<1>(rows[i]))) {
      first = i;
      break;
    }
  }
  if (!first.has_value()) return near ? std::pair<std::size_t, std::size_t>{0, 0}
                                      : std::pair<std::size_t, std::size_t>{0, rows.size()};
  if (!near) return {0, rows.size()};
  std::size_t last = *first;
  for (std::size_t i = rows.size(); i > *first; --i) {
    if (in_view(std::get<1>(rows[i - 1]))) {
      last = i - 1;
      break;
    }
  }
  std::size_t lo = *first;
  for (std::size_t i = *first; i > 0; --i) {
    if (std::get<2>(rows[i - 1])) {
      lo = i - 1;
      break;
    }
  }
  std::size_t hi = last;
  for (std::size_t i = last + 1; i < rows.size(); ++i) {
    if (std::get<2>(rows[i])) {
      hi = i;
      break;
    }
  }
  return {lo, hi + 1};
}

[[nodiscard]] inline std::size_t tab_step(std::size_t n, std::optional<std::size_t> current,
                                          bool shift) {
  if (n == 0) return 0;
  if (current.has_value()) {
    const std::size_t i = *current % n;
    return shift ? (i + n - 1) % n : (i + 1) % n;
  }
  return shift ? n - 1 : 0;
}

inline void scroll_into_view(Scroll& scroll, std::array<float, 4> rect, const Columns& cols,
                             float content) {
  const float y = rect[1];
  const float h = rect[3];
  if (y < cols.top) {
    scroll.amount -= cols.top - y;
  } else if (y + h > cols.bottom) {
    scroll.amount += y + h - cols.bottom;
  }
  scroll.clamp(cols.top, cols.bottom, content);
}

enum class CaptureKind : std::uint8_t { Key, Pad };
struct Capture {
  CaptureKind kind = CaptureKind::Key;
  std::string name;
  [[nodiscard]] bool operator==(const Capture& o) const { return kind == o.kind && name == o.name; }
};

struct ShownKey {
  std::string text;
  [[nodiscard]] bool operator==(const ShownKey& o) const { return text == o.text; }
};
struct ShownPad {
  std::optional<std::string> glyph;
  std::string cancel;
  [[nodiscard]] bool operator==(const ShownPad& o) const { return glyph == o.glyph && cancel == o.cancel; }
};
using Shown = std::variant<ShownKey, ShownPad>;

enum class Reset : std::uint8_t { None, Default, Changed };
[[nodiscard]] inline bool reset_shown(Reset r) { return r != Reset::None; }

struct Binding {
  Capture capture;
  Shown shown;
  std::vector<std::string> shared;
  Reset reset = Reset::None;
};

using SliderValue = std::tuple<float, std::optional<std::uint32_t>, std::string>;
using Value = std::variant<bool, std::string, SliderValue, Binding, std::monostate, std::nullptr_t>;

enum class EventKind : std::uint8_t { ButtonClick, Changed, SliderDrag, Other };
struct OutputEvent {
  EventKind kind = EventKind::Other;
  [[nodiscard]] bool operator==(const OutputEvent& o) const { return kind == o.kind; }
};
struct OutputBind {
  Capture capture;
  [[nodiscard]] bool operator==(const OutputBind& o) const { return capture == o.capture; }
};
struct OutputDone {
  [[nodiscard]] bool operator==(const OutputDone&) const { return true; }
};
struct OutputOther {
  [[nodiscard]] bool operator==(const OutputOther&) const { return true; }
};
using Output = std::variant<OutputEvent, OutputBind, OutputDone, OutputOther>;

[[nodiscard]] inline bool changes_settings(const std::vector<Output>& outputs) {
  for (const auto& out : outputs) {
    if (std::holds_alternative<OutputBind>(out)) return true;
    if (const auto* ev = std::get_if<OutputEvent>(&out)) {
      if (ev->kind == EventKind::Changed || ev->kind == EventKind::SliderDrag) return true;
    }
  }
  return false;
}

template <typename R> struct Row {
  R id{};
  std::string name;
  Value value = std::monostate{};
  std::string about;
  std::optional<std::string> chosen;
  bool live = true;
  std::optional<std::string> why;
};

template <typename R> struct Group {
  std::string name;
  std::vector<Row<R>> rows;
};

template <typename P, typename R> struct Sheet {
  P id{};
  std::string name;
  std::string about;
  std::vector<Group<R>> groups;
  bool listed = true;
  std::optional<std::string> heading;
};

template <typename P, typename R> using Target = std::variant<R, std::pair<std::string, R>, P, std::monostate, char>;
// Simpler target representation for deterministic logic tests:
template <typename P, typename R> struct TargetRow { R row; bool operator==(const TargetRow& o) const { return row == o.row; } };
template <typename P, typename R> struct TargetReset { R row; bool operator==(const TargetReset& o) const { return row == o.row; } };
template <typename P, typename R> struct TargetPage { P page; bool operator==(const TargetPage& o) const { return page == o.page; } };
struct TargetSearch { bool operator==(const TargetSearch&) const { return true; } };
struct TargetUndo { bool operator==(const TargetUndo&) const { return true; } };
struct TargetApply { bool operator==(const TargetApply&) const { return true; } };
struct TargetDone { bool operator==(const TargetDone&) const { return true; } };
template <typename P, typename R>
using FocusTarget = std::variant<TargetRow<P, R>, TargetReset<P, R>, TargetPage<P, R>, TargetSearch,
                                 TargetUndo, TargetApply, TargetDone>;

// FNV-1a 64-bit stable stamp for deterministic parity tests.
[[nodiscard]] inline std::uint64_t stamp_string(std::string_view s) {
  std::uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) {
    h ^= static_cast<std::uint64_t>(c);
    h *= 1099511628211ull;
  }
  return h;
}

[[nodiscard]] inline std::uint64_t stamp_of(std::string_view debug_like) {
  return stamp_string(debug_like);
}

} // namespace facile::ui::settings_shell
