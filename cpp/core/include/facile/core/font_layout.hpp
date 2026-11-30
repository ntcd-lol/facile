#pragma once

// Deterministic text shaping/layout logic ported from
// crates/horizon-client-render/src/font.rs (measurement, wrapping, splitting,
// fit) and the text pieces it uses from horizon-client-core/src/text.rs.

#include "facile/core/bidi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::core::font_layout {

struct Rect {
  float u0 = 0.0f;
  float v0 = 0.0f;
  float u1 = 0.0f;
  float v1 = 0.0f;
  std::uint32_t w = 0;
  std::uint32_t h = 0;
};

struct Glyph {
  std::optional<Rect> rect;
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
  float advance = 0.0f;
  float offset = 0.0f;
};

struct InlineObject {
  std::string fallback;
};

struct Style {
  std::optional<std::uint32_t> color;
  std::optional<std::uint32_t> shadow_color;
  std::optional<bool> bold;
  std::optional<bool> italic;
  std::optional<bool> underlined;
  std::optional<bool> strikethrough;
  std::optional<bool> obfuscated;
  std::optional<std::string> font;
  std::optional<InlineObject> inline_object;

  [[nodiscard]] bool is_bold() const { return bold.has_value() && *bold; }
  [[nodiscard]] bool is_italic() const { return italic.has_value() && *italic; }

  void inherit(const Style& base) {
    if (!color) color = base.color;
    if (!shadow_color) shadow_color = base.shadow_color;
    if (!bold) bold = base.bold;
    if (!italic) italic = base.italic;
    if (!underlined) underlined = base.underlined;
    if (!strikethrough) strikethrough = base.strikethrough;
    if (!obfuscated) obfuscated = base.obfuscated;
    if (!font) font = base.font;
  }

  [[nodiscard]] bool operator==(const Style& o) const {
    return color == o.color && shadow_color == o.shadow_color && bold == o.bold &&
           italic == o.italic && underlined == o.underlined && strikethrough == o.strikethrough &&
           obfuscated == o.obfuscated && font == o.font &&
           inline_object.has_value() == o.inline_object.has_value() &&
           (!inline_object || inline_object->fallback == o.inline_object->fallback);
  }
};

struct Span {
  std::string text;
  Style style;
};

struct Text {
  std::vector<Span> spans;

  static Text empty() { return {}; }
  static Text literal(std::string s) {
    if (s.empty()) return {};
    Text t;
    t.spans.push_back(Span{std::move(s), Style{}});
    return t;
  }
  Text& append(const Text& other) {
    spans.insert(spans.end(), other.spans.begin(), other.spans.end());
    return *this;
  }
  Text& append(std::string s) { return append(literal(std::move(s))); }

  Text with_style(const Style& style) const {
    Text out = *this;
    for (auto& sp : out.spans) sp.style.inherit(style);
    return out;
  }

  [[nodiscard]] std::string plain() const {
    std::string out;
    for (const auto& sp : spans) {
      if (sp.style.inline_object && sp.text == "\xEF\xBF\xBC") out += sp.style.inline_object->fallback;
      else out += sp.text;
    }
    return out;
  }

  [[nodiscard]] bool is_empty() const {
    for (const auto& sp : spans) if (!sp.text.empty()) return false;
    return true;
  }
};

[[nodiscard]] inline std::vector<char32_t> utf8_to_u32(std::string_view s) {
  return bidi::utf8_to_u32(s);
}
[[nodiscard]] inline std::string u32_to_utf8(const std::vector<char32_t>& chars) {
  return bidi::u32_to_utf8(chars);
}

inline constexpr std::pair<char, std::uint32_t> kLegacyColors[] = {
    {'0', 0x000000u}, {'1', 0x0000AAu}, {'2', 0x00AA00u}, {'3', 0x00AAAAu},
    {'4', 0xAA0000u}, {'5', 0xAA00AAu}, {'6', 0xFFAA00u}, {'7', 0xAAAAAAu},
    {'8', 0x555555u}, {'9', 0x5555FFu}, {'a', 0x55FF55u}, {'b', 0x55FFFFu},
    {'c', 0xFF5555u}, {'d', 0xFF55FFu}, {'e', 0xFFFF55u}, {'f', 0xFFFFFFu},
};

[[nodiscard]] inline Style legacy_format(const Style& style, char code, const Style& reset) {
  char c = static_cast<char>(std::tolower(static_cast<unsigned char>(code)));
  for (auto [k, col] : kLegacyColors) {
    if (k == c) {
      Style s = style;
      s.color = col;
      s.bold = false;
      s.italic = false;
      s.underlined = false;
      s.strikethrough = false;
      s.obfuscated = false;
      return s;
    }
  }
  Style s = style;
  switch (c) {
    case 'k': s.obfuscated = true; break;
    case 'l': s.bold = true; break;
    case 'm': s.strikethrough = true; break;
    case 'n': s.underlined = true; break;
    case 'o': s.italic = true; break;
    case 'r': s = reset; break;
    default: break;
  }
  return s;
}

[[nodiscard]] inline Text resolve_legacy(const Text& text) {
  bool has = false;
  for (const auto& sp : text.spans) if (sp.text.find("\xC2\xA7") != std::string::npos || sp.text.find('\xA7') != std::string::npos) { has = true; break; }
  // also check for section sign U+00A7 in UTF-8: C2 A7
  if (!has) {
    for (const auto& sp : text.spans) if (sp.text.find("\xC2\xA7") != std::string::npos) { has = true; break; }
  }
  if (!has) return text;
  Text out;
  for (const auto& span : text.spans) {
    Style style = span.style;
    std::string current;
    const std::vector<char32_t> chars = utf8_to_u32(span.text);
    for (std::size_t i = 0; i < chars.size(); ++i) {
      if (chars[i] == U'\u00A7') {
        if (i + 1 >= chars.size()) break;
        char32_t code = chars[++i];
        Style next = legacy_format(style, static_cast<char>(code < 128 ? code : '?'), span.style);
        if (!(next == style)) {
          if (!current.empty()) { out.spans.push_back(Span{current, style}); current.clear(); }
          style = next;
        }
      } else {
        current += u32_to_utf8(std::vector<char32_t>{chars[i]});
      }
    }
    if (!current.empty()) out.spans.push_back(Span{current, style});
  }
  return out;
}

[[nodiscard]] inline Text resolved(const Text& text) {
  for (const auto& sp : text.spans) if (sp.text.find("\xC2\xA7") != std::string::npos) return resolve_legacy(text);
  return text;
}

struct CharStyle {
  char32_t c;
  Style style;
};

[[nodiscard]] inline std::vector<CharStyle> chars(const Text& text) {
  std::vector<CharStyle> out;
  for (const auto& sp : text.spans) {
    for (char32_t c : utf8_to_u32(sp.text)) out.push_back(CharStyle{c, sp.style});
  }
  return out;
}

[[nodiscard]] inline Text slice(const Text& text, std::size_t from, std::size_t to) {
  Text out;
  std::size_t index = 0;
  for (const auto& span : text.spans) {
    std::string part;
    for (char32_t c : utf8_to_u32(span.text)) {
      if (index >= from && index < to) part += u32_to_utf8(std::vector<char32_t>{c});
      ++index;
    }
    if (!part.empty()) out.spans.push_back(Span{part, span.style});
  }
  return out;
}

[[nodiscard]] inline Text visual(const Text& text, bool default_rtl) {
  std::vector<char32_t> all_chars;
  std::vector<Style> styles;
  for (const auto& sp : text.spans) {
    for (char32_t c : utf8_to_u32(sp.text)) {
      all_chars.push_back(c);
      styles.push_back(sp.style);
    }
  }
  if (bidi::unchanged(all_chars, default_rtl)) return text;
  const auto reordered = bidi::reorder(all_chars, default_rtl);
  Text out;
  for (auto [c, at] : reordered) {
    if (!out.spans.empty() && out.spans.back().style == styles[at]) {
      out.spans.back().text += u32_to_utf8(std::vector<char32_t>{c});
    } else {
      out.spans.push_back(Span{u32_to_utf8(std::vector<char32_t>{c}), styles[at]});
    }
  }
  return out;
}

[[nodiscard]] inline bool fishy_advance(float advance) {
  return !(advance >= 0.0f && advance <= 32.0f);
}

class Font {
 public:
  using GlyphFn = std::function<Glyph(char32_t, const Style&)>;

  Font() = default;
  explicit Font(GlyphFn glyph_fn) : glyph_fn_(std::move(glyph_fn)) {}

  void set_glyph_fn(GlyphFn fn) { glyph_fn_ = std::move(fn); }

  [[nodiscard]] Glyph glyph(char32_t c) const { return glyph_styled(c, Style{}); }
  [[nodiscard]] Glyph glyph_styled(char32_t c, const Style& style) const {
    if (glyph_fn_) return glyph_fn_(c, style);
    return missing_;
  }

  [[nodiscard]] float advance(char32_t c, const Style& style) const {
    if (c == U'\uFFFC' && style.inline_object.has_value()) return 8.0f;
    const Glyph g = glyph_styled(c, style);
    return g.advance + (style.is_bold() ? g.offset : 0.0f);
  }

  [[nodiscard]] float width(std::string_view s) const {
    if (s.find("\xC2\xA7") != std::string_view::npos) {
      return width_text(legacy_text(std::string(s)));
    }
    const auto chars32 = utf8_to_u32(s);
    if (bidi::unchanged(chars32, false)) {
      float w = 0.0f;
      for (char32_t c : chars32) w += glyph(c).advance;
      return std::ceil(w);
    }
    const auto reordered = bidi::reorder(chars32, false);
    float w = 0.0f;
    for (auto [c, _] : reordered) w += glyph(c).advance;
    return std::ceil(w);
  }

  [[nodiscard]] float width_text(const Text& t) const {
    const Text r = resolved(t);
    const Text vis = visual(r, false);
    float w = 0.0f;
    for (const auto& ch : chars(vis)) w += advance(ch.c, ch.style);
    return std::ceil(w);
  }

  [[nodiscard]] float width_drawn(const Text& t) const {
    const Text vis = visual(t, false);
    float w = 0.0f;
    for (const auto& ch : chars(vis)) w += advance(ch.c, ch.style);
    return std::ceil(w);
  }

  [[nodiscard]] std::vector<std::pair<Text, bool>> split_lines(const Text& t, float max_width) const {
    max_width = std::max(1.0f, max_width);
    const auto cs = chars(t);
    const std::size_t n = cs.size();
    std::vector<std::pair<Text, bool>> out;
    std::size_t start = 0;
    bool wrapped = false;
    bool force_new_line = false;
    for (;;) {
      float w = 0.0f;
      bool had_visible = false;
      std::optional<std::size_t> last_space;
      std::optional<std::size_t> split = std::nullopt;
      for (std::size_t i = start; i < n; ++i) {
        const char32_t c = cs[i].c;
        const Style& style = cs[i].style;
        if (c == U'\n') { split = i; break; }
        if (c == U' ') last_space = i;
        const float adv = advance(c, style);
        w += adv;
        if (!had_visible || w <= max_width) {
          had_visible = had_visible || adv != 0.0f;
        } else {
          split = last_space.has_value() ? last_space : std::optional<std::size_t>(i);
          break;
        }
      }
      if (!split.has_value()) break;
      const std::size_t at = *split;
      const bool new_line = cs[at].c == U'\n';
      const std::size_t skip = (new_line || cs[at].c == U' ') ? 1u : 0u;
      force_new_line = new_line;
      out.push_back({slice(t, start, at), wrapped});
      wrapped = !new_line;
      start = at + skip;
    }
    if (start < n) out.push_back({slice(t, start, n), wrapped});
    else if (force_new_line) out.push_back({Text::empty(), false});
    return out;
  }

  [[nodiscard]] std::vector<Text> wrap_components(const Text& t, int max_width) const {
    auto lines = split_lines(t, static_cast<float>(max_width));
    std::vector<Text> out;
    out.reserve(lines.size());
    for (auto& [line, wrapped] : lines) {
      if (wrapped) {
        Text ind = Text::literal(" ");
        ind.append(line);
        out.push_back(std::move(ind));
      } else {
        out.push_back(std::move(line));
      }
    }
    if (out.empty()) out.push_back(Text::empty());
    return out;
  }

  [[nodiscard]] std::size_t fit(std::string_view s, float width) const {
    float w = 0.0f;
    std::size_t i = 0;
    for (char32_t c : utf8_to_u32(s)) {
      w += glyph(c).advance;
      if (w > width) return i;
      ++i;
    }
    return i;
  }

  [[nodiscard]] std::size_t fit_reverse(std::string_view s, float width) const {
    float w = 0.0f;
    std::size_t i = 0;
    auto chars32 = utf8_to_u32(s);
    for (auto it = chars32.rbegin(); it != chars32.rend(); ++it) {
      w += glyph(*it).advance;
      if (w > width) return i;
      ++i;
    }
    return i;
  }

  [[nodiscard]] std::vector<Text> split(const Text& t, float max_width) const {
    auto cs = chars(t);
    std::vector<Text> lines;
    std::size_t start = 0;
    while (start < cs.size()) {
      float w = 0.0f;
      std::size_t end = cs.size();
      std::size_t next = cs.size();
      std::optional<std::size_t> last_space;
      for (std::size_t i = start; i < cs.size(); ++i) {
        if (cs[i].c == U'\n') { end = i; next = i + 1; break; }
        if (cs[i].c == U' ') last_space = i;
        w += advance(cs[i].c, cs[i].style);
        if (w > max_width) {
          if (last_space.has_value() && *last_space > start) { end = *last_space; next = *last_space + 1; }
          else { end = std::max(i, start + 1); next = end; }
          break;
        }
      }
      lines.push_back(slice(t, start, end));
      start = next;
      if (start == cs.size() && !cs.empty() && cs.back().c == U'\n') lines.push_back(Text::empty());
    }
    if (lines.empty()) lines.push_back(Text::empty());
    return lines;
  }

  static Text legacy_text(std::string s) {
    Text out;
    Style style;
    std::string current;
    const auto chars32 = utf8_to_u32(s);
    for (std::size_t i = 0; i < chars32.size(); ++i) {
      if (chars32[i] != U'\u00A7') { current += u32_to_utf8({chars32[i]}); continue; }
      if (i + 1 >= chars32.size()) break;
      if (!current.empty()) { out.spans.push_back(Span{current, style}); current.clear(); }
      char32_t code = chars32[++i];
      char cc = static_cast<char>(code < 128 ? std::tolower(static_cast<unsigned char>(static_cast<char>(code))) : 0);
      bool is_color = false;
      for (auto [k, col] : kLegacyColors) { if (k == cc) { style = Style{}; style.color = col; is_color = true; break; } }
      if (!is_color) {
        switch (cc) {
          case 'k': style.obfuscated = true; break;
          case 'l': style.bold = true; break;
          case 'm': style.strikethrough = true; break;
          case 'n': style.underlined = true; break;
          case 'o': style.italic = true; break;
          case 'r': style = Style{}; break;
          default: break;
        }
      }
    }
    if (!current.empty()) out.spans.push_back(Span{current, style});
    return out;
  }

  [[nodiscard]] std::vector<Text> split_formatted(const Text& t, float max_width) const {
    max_width = std::max(1.0f, max_width);
    std::vector<Part> parts;
    for (const auto& sp : t.spans) {
      auto chars32 = utf8_to_u32(sp.text);
      if (!chars32.empty()) parts.push_back({std::move(chars32), sp.style});
    }
    std::vector<char32_t> flat;
    for (const auto& p : parts) flat.insert(flat.end(), p.text.begin(), p.text.end());
    std::vector<Text> out;
    bool force_new_line = false;
    while (true) {
      auto br = line_break(parts, max_width);
      if (!br.has_value()) break;
      auto [at, split_style] = *br;
      const char32_t tail = flat[at];
      const bool new_line = tail == U'\n';
      const std::size_t skip = (new_line || tail == U' ') ? 1u : 0u;
      force_new_line = new_line;
      out.push_back(split_at(parts, at, skip, split_style));
      flat.erase(flat.begin(), flat.begin() + static_cast<std::ptrdiff_t>(at + skip));
    }
    if (!parts.empty()) {
      Text rest;
      for (auto& p : parts) rest.spans.push_back(Span{u32_to_utf8(p.text), p.style});
      out.push_back(std::move(rest));
    } else if (force_new_line) {
      out.push_back(Text::empty());
    }
    return out;
  }

 private:
  struct Part { std::vector<char32_t> text; Style style; };

  [[nodiscard]] std::optional<std::pair<std::size_t, Style>> line_break(
      const std::vector<Part>& parts, float max_width) const {
    float width = 0.0f;
    bool had_visible = false;
    std::optional<std::pair<std::size_t, Style>> last_space;
    std::size_t offset = 0;
    for (const auto& [contents, part_style] : parts) {
      Style style = part_style;
      std::size_t i = 0;
      while (i < contents.size()) {
        const char32_t c = contents[i];
        if (c == U'\u00A7') {
          if (i + 1 >= contents.size()) break;
          const char32_t code = contents[i + 1];
          style = legacy_format(style, static_cast<char>(code < 128 ? code : '?'), Style{});
          // Reset in legacy_format uses passed reset; Rust passes span.style as reset in resolve_legacy,
          // but in line_break it passes Style::default() as reset? Check: Rust: style = legacy_format(&style, code, &Style::default());
          i += 2;
          continue;
        }
        const std::size_t at = offset + i;
        if (c == U'\n') return std::make_pair(at, style);
        if (c == U' ') last_space = std::make_pair(at, style);
        const float adv = advance(c, style);
        width += adv;
        if (had_visible && width > max_width) return last_space.has_value() ? last_space : std::optional<std::pair<std::size_t, Style>>(std::make_pair(at, style));
        had_visible = had_visible || adv != 0.0f;
        ++i;
      }
      offset += contents.size();
    }
    return std::nullopt;
  }

  static Text split_at(std::vector<Part>& parts, std::size_t at, std::size_t skip, const Style& style) {
    Text line;
    auto push = [&](const std::vector<char32_t>& text, const Style& st) {
      line.spans.push_back(Span{u32_to_utf8(text), st});
    };
    std::size_t position = at;
    bool in_skip = false;
    while (!parts.empty()) {
      auto& [text, part_style] = parts.front();
      const std::size_t size = text.size();
      if (!in_skip) {
        if (position > size) {
          push(text, part_style);
          parts.erase(parts.begin());
          position -= size;
          continue;
        }
        if (position > 0) push(std::vector<char32_t>(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(position)), part_style);
        position += skip;
        in_skip = true;
      }
      if (position <= size) {
        if (position == size) {
          parts.erase(parts.begin());
        } else {
          parts.front() = Part{std::vector<char32_t>(text.begin() + static_cast<std::ptrdiff_t>(position), text.end()), style};
        }
        break;
      }
      parts.erase(parts.begin());
      position -= size;
    }
    return line;
  }

  GlyphFn glyph_fn_;
  Glyph missing_{std::nullopt, 0.0f, 0.0f, 5.0f, 8.0f, 6.0f, 1.0f};
};

} // namespace facile::core::font_layout
