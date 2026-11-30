#pragma once

// Deterministic GUI draw/state logic ported from
// crates/horizon-client-render/src/screen_draw.rs. Rendering backends and
// font/atlas painting stay in Rust; this module keeps the pure data and math
// that parity tests and C++ callers can exercise without GPU state.

#include <array>

#include "facile/core/jmath.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace facile::ui::screen_draw {

inline constexpr std::int32_t kWhite = -1;
inline constexpr std::uint32_t kGray = 0xAAAAAAu;
inline constexpr std::uint32_t kDarkGray = 0x555555u;

struct TextSpan {
  std::string text;
  std::uint32_t color = 0xFFFFFFu;
  bool bold = false;
  bool italic = false;
  bool underlined = false;
  bool strikethrough = false;
  bool obfuscated = false;
};

struct Text {
  std::vector<TextSpan> spans;

  [[nodiscard]] static Text literal(std::string value, std::uint32_t color = 0xFFFFFFu) {
    Text t;
    if (!value.empty()) t.spans.push_back(TextSpan{std::move(value), color});
    return t;
  }

  [[nodiscard]] static Text empty() { return {}; }

  [[nodiscard]] bool is_empty() const {
    for (const auto& s : spans) {
      if (!s.text.empty()) return false;
    }
    return true;
  }

  [[nodiscard]] std::string plain() const {
    std::string out;
    for (const auto& s : spans) out += s.text;
    return out;
  }

  void push(Text other) {
    for (auto& s : other.spans) spans.push_back(std::move(s));
  }

  [[nodiscard]] Text append(Text other) const {
    Text out = *this;
    out.push(std::move(other));
    return out;
  }

  [[nodiscard]] Text with_color(std::uint32_t color) const {
    Text out = *this;
    for (auto& s : out.spans) s.color = color;
    return out;
  }
};

struct DrawSprite {
  std::string sprite;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t w = 0;
  std::int32_t h = 0;
  std::int32_t color = kWhite;
};

struct DrawBlit {
  std::string texture;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t w = 0;
  std::int32_t h = 0;
  float u = 0.0F;
  float v = 0.0F;
  std::int32_t src_w = 0;
  std::int32_t src_h = 0;
  std::int32_t tex_w = 0;
  std::int32_t tex_h = 0;
  std::int32_t color = kWhite;
};

struct DrawFill {
  std::int32_t x0 = 0;
  std::int32_t y0 = 0;
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
  std::int32_t color = 0;
};

struct DrawHighlight {
  std::int32_t x0 = 0;
  std::int32_t y0 = 0;
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
};

struct DrawText {
  Text text;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t color = kWhite;
  bool shadow = false;
};

struct DrawScissor {
  std::int32_t x0 = 0;
  std::int32_t y0 = 0;
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
};

struct DrawNoScissor {};

struct DrawTooltip {
  std::vector<Text> lines;
  std::int32_t x = 0;
  std::int32_t y = 0;
};

using Draw = std::variant<DrawSprite, DrawBlit, DrawFill, DrawHighlight, DrawText, DrawScissor,
                          DrawNoScissor, DrawTooltip>;

enum class Backdrop : std::uint8_t {
  None = 0,
  Panorama = 1,
};

inline void fill(std::vector<Draw>& out, std::int32_t x0, std::int32_t y0, std::int32_t x1,
                 std::int32_t y1, std::int32_t color) {
  out.push_back(DrawFill{(std::min)(x0, x1), (std::min)(y0, y1), (std::max)(x0, x1), (std::max)(y0, y1),
                         color});
}

inline void sprite(std::vector<Draw>& out, std::string name, std::int32_t x, std::int32_t y,
                   std::int32_t w, std::int32_t h) {
  out.push_back(DrawSprite{std::move(name), x, y, w, h, kWhite});
}

inline void blit(std::vector<Draw>& out, std::string texture, std::int32_t x, std::int32_t y,
                 std::pair<float, float> uv, std::int32_t w, std::int32_t h,
                 std::pair<std::int32_t, std::int32_t> tex) {
  out.push_back(DrawBlit{std::move(texture), x, y, w, h, uv.first, uv.second, w, h, tex.first,
                         tex.second, kWhite});
}

inline void text(std::vector<Draw>& out, Text value, std::int32_t x, std::int32_t y,
                 std::int32_t color, bool shadow) {
  if ((static_cast<std::uint32_t>(color) >> 24) != 0u) {
    out.push_back(DrawText{std::move(value), x, y, color, shadow});
  }
}

inline void text_as_typed(std::vector<Draw>& out, Text value, std::int32_t x, std::int32_t y,
                          std::int32_t color, bool shadow) {
  if ((static_cast<std::uint32_t>(color) >> 24) != 0u) {
    out.push_back(DrawText{std::move(value), x, y, color, shadow});
  }
}

[[nodiscard]] inline std::int32_t center_left(std::int32_t anchor, std::int32_t width) {
  return anchor - width / 2;
}

[[nodiscard]] inline bool inside(std::pair<std::int32_t, std::int32_t> mouse, std::int32_t x,
                                 std::int32_t y, std::int32_t w, std::int32_t h) {
  return mouse.first >= x && mouse.second >= y && mouse.first < x + w && mouse.second < y + h;
}

// ActiveTextCollector.defaultScrollingHelper / scroll_offset in screen_draw.rs.
inline constexpr double kPeriodPerScrolledPixel = 0.5;
inline constexpr double kMinScrollPeriod = 3.0;

[[nodiscard]] inline std::int32_t scroll_offset(std::int32_t max_position, std::int64_t now_ms) {
  const double time = static_cast<double>(now_ms) / 1000.0;
  const double period =
      (std::max)(static_cast<double>(max_position) * kPeriodPerScrolledPixel, kMinScrollPeriod);
  const double alpha =
      facile::core::jmath::sin((3.14159265358979323846 / 2.0) *
                                facile::core::jmath::cos(3.14159265358979323846 * 2.0 * time /
                                                         period)) /
          2.0 +
      0.5;
  return static_cast<std::int32_t>(0.0 + alpha * (static_cast<double>(max_position) - 0.0));
}

// ScreenRectangle.intersection: empty (0,0,0,0) when no overlap.
[[nodiscard]] inline std::array<std::int32_t, 4> intersect(std::array<std::int32_t, 4> a,
                                                           std::array<std::int32_t, 4> b) {
  const std::int32_t x0 = a[0] > b[0] ? a[0] : b[0];
  const std::int32_t y0 = a[1] > b[1] ? a[1] : b[1];
  const std::int32_t x1 = a[2] < b[2] ? a[2] : b[2];
  const std::int32_t y1 = a[3] < b[3] ? a[3] : b[3];
  const std::array<std::int32_t, 4> rect{x0, y0, x1, y1};
  if (rect[0] < rect[2] && rect[1] < rect[3]) return rect;
  return {0, 0, 0, 0};
}

[[nodiscard]] inline std::size_t utf16_len(std::string_view s) {
  std::size_t units = 0;
  for (std::size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0;
    std::size_t len = 1;
    if ((c & 0x80u) == 0) {
      cp = c;
    } else if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
      cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      len = 2;
    } else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
      cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      len = 3;
    } else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
      cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
      len = 4;
    } else {
      cp = 0xFFFDu;
    }
    units += cp > 0xFFFFu ? 2u : 1u;
    i += len;
  }
  return units;
}

[[nodiscard]] inline std::string utf16_prefix(std::string_view s, std::size_t max_units) {
  std::size_t units = 0;
  std::size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0;
    std::size_t len = 1;
    if ((c & 0x80u) == 0) {
      cp = c;
    } else if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
      cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      len = 2;
    } else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
      cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      len = 3;
    } else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
      cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
      len = 4;
    } else {
      cp = 0xFFFDu;
    }
    const std::size_t n = cp > 0xFFFFu ? 2u : 1u;
    if (units + n > max_units) return std::string(s.substr(0, i));
    units += n;
    i += len;
  }
  return std::string(s);
}

[[nodiscard]] inline std::vector<char32_t> chars32(std::string_view s) {
  std::vector<char32_t> out;
  for (std::size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    char32_t cp = 0xFFFDu;
    std::size_t len = 1;
    if ((c & 0x80u) == 0) {
      cp = c;
    } else if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
      cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      len = 2;
    } else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
      cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      len = 3;
    } else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
      cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
      len = 4;
    }
    out.push_back(cp);
    i += len;
  }
  return out;
}

[[nodiscard]] inline std::string from_chars32(const std::vector<char32_t>& chars, std::size_t from,
                                              std::size_t to) {
  std::string out;
  const std::size_t end = (std::min)(to, chars.size());
  for (std::size_t i = (std::min)(from, end); i < end; ++i) {
    const char32_t cp = chars[i];
    if (cp <= 0x7Fu) {
      out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
      out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
      out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
      out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
  }
  return out;
}

[[nodiscard]] inline std::size_t word_position(std::string_view value, std::ptrdiff_t dir,
                                               std::size_t from) {
  const auto c = chars32(value);
  std::size_t pos = (std::min)(from, c.size());
  if (dir < 0) {
    while (pos > 0 && c[pos - 1] == U' ') --pos;
    while (pos > 0 && c[pos - 1] != U' ') --pos;
  } else {
    while (pos < c.size() && c[pos] != U' ') ++pos;
    while (pos < c.size() && c[pos] == U' ') ++pos;
  }
  return pos;
}

// Minimal width callback for deterministic text-layout logic.
using WidthFn = std::function<std::int32_t(std::string_view)>;

[[nodiscard]] inline std::int32_t plain_fit(std::string_view s, std::int32_t max_width,
                                            bool tail, const WidthFn& width_of) {
  const auto c = chars32(s);
  if (!tail) {
    std::int32_t used = 0;
    std::size_t count = 0;
    for (char32_t ch : c) {
      std::string one = from_chars32({ch}, 0, 1);
      const std::int32_t w = width_of(one);
      if (used + w > max_width) break;
      used += w;
      ++count;
    }
    return static_cast<std::int32_t>(count);
  }
  std::int32_t used = 0;
  std::size_t count = 0;
  for (std::size_t i = c.size(); i > 0; --i) {
    std::string one = from_chars32({c[i - 1]}, 0, 1);
    const std::int32_t w = width_of(one);
    if (used + w > max_width) break;
    used += w;
    ++count;
  }
  return static_cast<std::int32_t>(count);
}

struct TextField {
  std::string value;
  std::size_t cursor = 0;
  std::size_t highlight = 0;
  std::size_t display = 0;
  std::size_t max_length = 32;
  bool bordered = true;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t width = 0;
  std::int32_t height = 0;
  bool focused = false;
  std::int32_t text_color = -2039584;
  bool text_shadow = true;
  std::optional<std::string> suggestion;
  std::string message;

  [[nodiscard]] static TextField make(std::int32_t x_, std::int32_t y_, std::int32_t w_,
                                      std::int32_t h_) {
    TextField f;
    f.x = x_;
    f.y = y_;
    f.width = w_;
    f.height = h_;
    return f;
  }

  [[nodiscard]] std::int32_t inner_width() const { return bordered ? width - 8 : width; }
  [[nodiscard]] std::int32_t text_x() const { return x + (bordered ? 4 : 0); }
  [[nodiscard]] std::int32_t text_y() const {
    return bordered ? y + (height - 8) / 2 : y;
  }
  [[nodiscard]] std::size_t value_chars() const { return chars32(value).size(); }

  void scroll_to(const WidthFn& width_of, std::size_t pos) {
    const std::size_t len = value_chars();
    display = (std::min)(display, len);
    const auto rest = from_chars32(chars32(value), display, len);
    const auto last = static_cast<std::size_t>(plain_fit(rest, inner_width(), false, width_of)) + display;
    std::ptrdiff_t d = static_cast<std::ptrdiff_t>(display);
    if (pos == display) {
      d -= plain_fit(value, inner_width(), true, width_of);
    }
    if (pos > last) {
      d += static_cast<std::ptrdiff_t>(pos - last);
    } else if (static_cast<std::ptrdiff_t>(pos) <= d) {
      d = static_cast<std::ptrdiff_t>(pos);
    }
    const std::ptrdiff_t clamped = std::clamp<std::ptrdiff_t>(d, 0, static_cast<std::ptrdiff_t>(len));
    display = static_cast<std::size_t>(clamped);
  }

  void set_cursor(const WidthFn& width_of, std::size_t pos) {
    cursor = (std::min)(pos, value_chars());
    scroll_to(width_of, cursor);
  }

  void set_highlight(const WidthFn& width_of, std::size_t pos) {
    highlight = (std::min)(pos, value_chars());
    scroll_to(width_of, highlight);
  }

  void move_cursor_to(const WidthFn& width_of, std::size_t pos, bool extend) {
    set_cursor(width_of, pos);
    if (!extend) set_highlight(width_of, cursor);
  }

  void set_value(const WidthFn& width_of, std::string_view new_value) {
    value = utf16_prefix(new_value, max_length);
    const std::size_t len = value_chars();
    move_cursor_to(width_of, len, false);
    set_highlight(width_of, cursor);
  }

  void set_cursor_and_highlight(const WidthFn& width_of, std::size_t pos) {
    set_cursor(width_of, pos);
    set_highlight(width_of, pos);
  }

  [[nodiscard]] std::string selected_text() const {
    const auto c = chars32(value);
    const std::size_t a = (std::min)(cursor, highlight);
    const std::size_t b = (std::max)(cursor, highlight);
    return from_chars32(c, a, b);
  }

  bool insert_text(const WidthFn& width_of, std::string_view input) {
    const std::size_t start = (std::min)(cursor, highlight);
    const std::size_t end = (std::max)(cursor, highlight);
    const auto all = chars32(value);
    std::size_t selected_units = 0;
    for (std::size_t i = start; i < end && i < all.size(); ++i) {
      selected_units += all[i] > 0xFFFFu ? 2u : 1u;
    }
    const std::size_t room =
        max_length > (utf16_len(value) - selected_units) ? max_length - (utf16_len(value) - selected_units) : 0;
    if (room == 0) return false;
    std::string filtered;
    for (char32_t ch : chars32(input)) {
      if (ch >= U' ' && ch != U'\u007f' && ch != U'\u00A7') {
        filtered += from_chars32({ch}, 0, 1);
      }
    }
    const std::string insert = utf16_prefix(filtered, room);
    const std::size_t n = chars32(insert).size();
    value = from_chars32(all, 0, start) + insert + from_chars32(all, end, all.size());
    set_cursor(width_of, start + n);
    set_highlight(width_of, cursor);
    return true;
  }

  bool delete_chars(const WidthFn& width_of, std::ptrdiff_t dir) {
    if (value.empty()) return false;
    if (highlight != cursor) return insert_text(width_of, "");
    const auto all = chars32(value);
    const std::ptrdiff_t pos_i =
        std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(cursor) + dir, 0,
                                   static_cast<std::ptrdiff_t>(all.size()));
    const std::size_t pos = static_cast<std::size_t>(pos_i);
    const std::size_t start = (std::min)(pos, cursor);
    const std::size_t end = (std::max)(pos, cursor);
    if (start == end) return false;
    value = from_chars32(all, 0, start) + from_chars32(all, end, all.size());
    set_cursor(width_of, start);
    move_cursor_to(width_of, start, false);
    return true;
  }

  [[nodiscard]] std::size_t word_pos(std::ptrdiff_t dir, std::size_t from) const {
    return word_position(value, dir, from);
  }

  void click(const WidthFn& width_of, double mouse_x, bool extend) {
    const std::int32_t pos = std::min<std::int32_t>(static_cast<std::int32_t>(std::floor(mouse_x)) - text_x(),
                                                    inner_width());
    const std::size_t len = value_chars();
    const auto rest = from_chars32(chars32(value), display, len);
    const std::size_t at = display + static_cast<std::size_t>(plain_fit(rest, pos, false, width_of));
    move_cursor_to(width_of, at, extend);
  }

  [[nodiscard]] bool contains(double px, double py) const {
    return px >= static_cast<double>(x) && py >= static_cast<double>(y) &&
           px < static_cast<double>(x + width) && py < static_cast<double>(y + height);
  }
};

} // namespace facile::ui::screen_draw
