#pragma once

#include "facile/core/jmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace facile::ui::layout {

// GuiSpriteScaling.NineSlice: size in GUI pixels, borders [left, top, right, bottom],
// and whether the edges and centre stretch rather than tile.
struct NineSlice {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::array<std::uint32_t, 4> border{0, 0, 0, 0}; // l, t, r, b
  bool stretch_inner = false;

  [[nodiscard]] bool operator==(const NineSlice&) const = default;
};

// NineSlice.validate: borders that meet leave no centre slice, so the sprite has no
// nine-slice metadata (vanilla draws it as a stretch).
[[nodiscard]] inline bool nine_slice_valid(const NineSlice& n) {
  const auto [l, t, r, b] = n.border;
  return l + r < n.width && t + b < n.height;
}

// Minimal JSON-like value for parse_nine_slice tests/ports. We keep the parser
// deterministic and dependency-free by accepting a pre-parsed shape from callers in C++
// tests, and also provide a small parser for the exact mcmeta form used by Rust tests.
struct JsonValue {
  enum class Kind { Null, Bool, Number, String, Object };
  Kind kind = Kind::Null;
  bool bool_value = false;
  double number_value = 0.0;
  std::string string_value;
  std::vector<std::pair<std::string, JsonValue>> object_value;

  [[nodiscard]] const JsonValue* get(const std::string& key) const {
    if (kind != Kind::Object) return nullptr;
    for (const auto& [k, v] : object_value) {
      if (k == key) return &v;
    }
    return nullptr;
  }
  [[nodiscard]] const JsonValue& operator[](const char* key) const {
    static const JsonValue kNull;
    const auto* v = get(key);
    return v ? *v : kNull;
  }
  [[nodiscard]] bool is_string(const char* s) const {
    return kind == Kind::String && string_value == s;
  }
  [[nodiscard]] std::optional<double> as_number() const {
    if (kind == Kind::Number) return number_value;
    return std::nullopt;
  }
  [[nodiscard]] std::optional<bool> as_bool() const {
    if (kind == Kind::Bool) return bool_value;
    return std::nullopt;
  }
};

namespace detail {

inline void skip_ws(const std::string& s, std::size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i;
}

inline bool consume(const std::string& s, std::size_t& i, char c) {
  skip_ws(s, i);
  if (i < s.size() && s[i] == c) {
    ++i;
    return true;
  }
  return false;
}

inline std::optional<std::string> parse_string(const std::string& s, std::size_t& i) {
  skip_ws(s, i);
  if (i >= s.size() || s[i] != '"') return std::nullopt;
  ++i;
  std::string out;
  while (i < s.size()) {
    char c = s[i++];
    if (c == '"') return out;
    if (c == '\\') {
      if (i >= s.size()) return std::nullopt;
      char e = s[i++];
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (i + 4 > s.size()) return std::nullopt;
          unsigned code = 0;
          for (int k = 0; k < 4; ++k) {
            char h = s[i++];
            code <<= 4;
            if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(10 + h - 'a');
            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(10 + h - 'A');
            else return std::nullopt;
          }
          if (code <= 0x7F) out.push_back(static_cast<char>(code));
          else if (code <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          }
          break;
        }
        default: return std::nullopt;
      }
    } else {
      out.push_back(c);
    }
  }
  return std::nullopt;
}

inline std::optional<JsonValue> parse_value(const std::string& s, std::size_t& i);

inline std::optional<JsonValue> parse_object(const std::string& s, std::size_t& i) {
  if (!consume(s, i, '{')) return std::nullopt;
  JsonValue v;
  v.kind = JsonValue::Kind::Object;
  skip_ws(s, i);
  if (consume(s, i, '}')) return v;
  while (true) {
    auto key = parse_string(s, i);
    if (!key) return std::nullopt;
    if (!consume(s, i, ':')) return std::nullopt;
    auto val = parse_value(s, i);
    if (!val) return std::nullopt;
    v.object_value.push_back({*key, std::move(*val)});
    skip_ws(s, i);
    if (consume(s, i, '}')) return v;
    if (!consume(s, i, ',')) return std::nullopt;
  }
}

inline std::optional<JsonValue> parse_number(const std::string& s, std::size_t& i) {
  skip_ws(s, i);
  std::size_t start = i;
  if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
  bool any = false;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') { any = true; ++i; }
  if (i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') { any = true; ++i; }
  }
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    ++i;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') { any = true; ++i; }
  }
  if (!any) return std::nullopt;
  try {
    JsonValue v;
    v.kind = JsonValue::Kind::Number;
    v.number_value = std::stod(s.substr(start, i - start));
    return v;
  } catch (...) {
    return std::nullopt;
  }
}

inline std::optional<JsonValue> parse_value(const std::string& s, std::size_t& i) {
  skip_ws(s, i);
  if (i >= s.size()) return std::nullopt;
  if (s[i] == '{') return parse_object(s, i);
  if (s[i] == '"') {
    auto str = parse_string(s, i);
    if (!str) return std::nullopt;
    JsonValue v;
    v.kind = JsonValue::Kind::String;
    v.string_value = std::move(*str);
    return v;
  }
  if (s.compare(i, 4, "true") == 0) { i += 4; JsonValue v; v.kind = JsonValue::Kind::Bool; v.bool_value = true; return v; }
  if (s.compare(i, 5, "false") == 0) { i += 5; JsonValue v; v.kind = JsonValue::Kind::Bool; v.bool_value = false; return v; }
  if (s.compare(i, 4, "null") == 0) { i += 4; return JsonValue{}; }
  return parse_number(s, i);
}

} // namespace detail

[[nodiscard]] inline std::optional<JsonValue> parse_json(const std::string& s) {
  std::size_t i = 0;
  auto v = detail::parse_value(s, i);
  if (!v) return std::nullopt;
  detail::skip_ws(s, i);
  if (i != s.size()) return std::nullopt;
  return v;
}

// A `gui.scaling` section of type `nine_slice`.
[[nodiscard]] inline std::optional<NineSlice> parse_nine_slice(const JsonValue& root) {
  const JsonValue* s = root.get("gui");
  if (!s) return std::nullopt;
  s = s->get("scaling");
  if (!s) return std::nullopt;
  const JsonValue* type = s->get("type");
  if (!type || !type->is_string("nine_slice")) return std::nullopt;
  auto size_u32 = [&](const char* k) -> std::optional<std::uint32_t> {
    const JsonValue* v = s->get(k);
    if (!v) return std::nullopt;
    auto n = v->as_number();
    if (!n || *n < 0) return std::nullopt;
    return static_cast<std::uint32_t>(*n);
  };
  const JsonValue* border = s->get("border");
  std::array<std::uint32_t, 4> b{0, 0, 0, 0};
  if (border) {
    if (border->kind == JsonValue::Kind::Number) {
      auto n = border->as_number();
      if (!n || *n < 0) return std::nullopt;
      b = {static_cast<std::uint32_t>(*n), static_cast<std::uint32_t>(*n),
           static_cast<std::uint32_t>(*n), static_cast<std::uint32_t>(*n)};
    } else if (border->kind == JsonValue::Kind::Object) {
      auto g = [&](const char* k) -> std::uint32_t {
        const JsonValue* v = border->get(k);
        if (!v) return 0;
        auto n = v->as_number();
        if (!n || *n < 0) return 0;
        return static_cast<std::uint32_t>(*n);
      };
      b = {g("left"), g("top"), g("right"), g("bottom")};
    }
  }
  auto width = size_u32("width");
  auto height = size_u32("height");
  if (!width || !height) return std::nullopt;
  NineSlice out;
  out.width = *width;
  out.height = *height;
  out.border = b;
  auto stretch = s->get("stretch_inner");
  out.stretch_inner = stretch ? stretch->as_bool().value_or(false) : false;
  if (!nine_slice_valid(out)) return std::nullopt;
  return out;
}

[[nodiscard]] inline std::optional<NineSlice> parse_nine_slice_json(const std::string& json) {
  auto root = parse_json(json);
  if (!root) return std::nullopt;
  return parse_nine_slice(*root);
}

// The region [x, y, w, h] of a sprite `size` GUI pixels large, in its own units
// (TextureAtlasSprite.getU(x / width)).
struct RectUv {
  float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
  std::uint32_t w = 0, h = 0;
};

[[nodiscard]] inline RectUv sub_uv(RectUv r, std::array<float, 2> size, std::array<float, 4> src) {
  const float du = (r.u1 - r.u0) / size[0];
  const float dv = (r.v1 - r.v0) / size[1];
  const float x = src[0], y = src[1], sw = src[2], sh = src[3];
  return RectUv{r.u0 + x * du, r.v0 + y * dv, r.u0 + (x + sw) * du, r.v0 + (y + sh) * dv,
                static_cast<std::uint32_t>(sw), static_cast<std::uint32_t>(sh)};
}

struct DrawQuad {
  float x = 0, y = 0, w = 0, h = 0;
  RectUv uv{};
  std::uint32_t color = 0;
};

// blitTiledSprite layout: src repeated over dst from its top left, last row/column cut.
inline void tile_layout(std::vector<DrawQuad>& out, RectUv r, std::array<float, 2> size,
                        std::array<float, 4> src, std::array<float, 4> dst, std::uint32_t color) {
  const auto [sx, sy, sw, sh] = src;
  const auto [dx, dy, dw, dh] = dst;
  if (sw <= 0.0F || sh <= 0.0F || dw <= 0.0F || dh <= 0.0F) return;
  for (float y = 0.0F; y < dh; y += sh) {
    const float h = std::min(sh, dh - y);
    for (float x = 0.0F; x < dw; x += sw) {
      const float w = std::min(sw, dw - x);
      out.push_back(DrawQuad{dx + x, dy + y, w, h, sub_uv(r, size, {sx, sy, w, h}), color});
    }
  }
}

// Nine-slice layout (GuiGraphicsExtractor.blitNineSlicedSprite).
inline void draw_nine_slice_layout(std::vector<DrawQuad>& out, RectUv r, NineSlice n,
                                   std::array<float, 4> dst_rect, std::uint32_t color) {
  const auto [x, y, w, h] = dst_rect;
  const std::array<float, 2> size{static_cast<float>(n.width), static_cast<float>(n.height)};
  const auto [sw, sh] = size;
  auto border = n.border;
  const float half_w = std::floor(w / 2.0F);
  const float half_h = std::floor(h / 2.0F);
  const float l = std::min(static_cast<float>(border[0]), half_w);
  const float t = std::min(static_cast<float>(border[1]), half_h);
  const float rr = std::min(static_cast<float>(border[2]), half_w);
  const float b = std::min(static_cast<float>(border[3]), half_h);

  auto part = [&](float tx, float ty, std::array<float, 4> dst) {
    if (dst[2] != 0.0F && dst[3] != 0.0F) {
      out.push_back(DrawQuad{dst[0], dst[1], dst[2], dst[3], sub_uv(r, size, {tx, ty, dst[2], dst[3]}), color});
    }
  };
  auto inner = [&](std::array<float, 4> dst, std::array<float, 4> src) {
    if (dst[2] <= 0.0F || dst[3] <= 0.0F) return;
    if (n.stretch_inner) {
      out.push_back(DrawQuad{dst[0], dst[1], dst[2], dst[3], sub_uv(r, size, src), color});
    } else {
      tile_layout(out, r, size, src, dst, color);
    }
  };

  if (w == sw && h == sh) {
    part(0.0F, 0.0F, {x, y, w, h});
    return;
  }
  if (h == sh) {
    part(0.0F, 0.0F, {x, y, l, h});
    inner({x + l, y, w - rr - l, h}, {l, 0.0F, sw - rr - l, sh});
    part(sw - rr, 0.0F, {x + w - rr, y, rr, h});
    return;
  }
  if (w == sw) {
    part(0.0F, 0.0F, {x, y, w, t});
    inner({x, y + t, w, h - b - t}, {0.0F, t, sw, sh - b - t});
    part(0.0F, sh - b, {x, y + h - b, w, b});
    return;
  }
  const float cw = w - rr - l;
  const float ch = h - b - t;
  const float scw = sw - rr - l;
  const float sch = sh - b - t;
  part(0.0F, 0.0F, {x, y, l, t});
  inner({x + l, y, cw, t}, {l, 0.0F, scw, t});
  part(sw - rr, 0.0F, {x + w - rr, y, rr, t});
  part(0.0F, sh - b, {x, y + h - b, l, b});
  inner({x + l, y + h - b, cw, b}, {l, sh - b, scw, b});
  part(sw - rr, sh - b, {x + w - rr, y + h - b, rr, b});
  inner({x, y + t, l, ch}, {0.0F, t, l, sch});
  inner({x + l, y + t, cw, ch}, {l, t, scw, sch});
  inner({x + w - rr, y + t, rr, ch}, {sw - rr, t, rr, sch});
}

[[nodiscard]] inline bool hovered(std::pair<float, float> cursor, float x, float y, float w, float h) {
  return cursor.first >= x && cursor.first < x + w && cursor.second >= y && cursor.second < y + h;
}

// TextAlignment.CENTER.calculateLeft at the box's integer centre: x + w/2 - width/2.
[[nodiscard]] inline float centered_left(float x, float w, float width) {
  return x + std::floor(w / 2.0F) - std::floor(width / 2.0F);
}

// defaultScrollingHelper's slide: one sine period every max(overflow * 0.5, 3) seconds.
[[nodiscard]] inline double scroll_offset(double overflow, std::int64_t now_ms) {
  const double period = std::max(overflow * 0.5, 3.0);
  const double seconds = static_cast<double>(now_ms) / 1000.0;
  constexpr double kTau = 6.28318530717958647692;
  constexpr double kPiHalf = 1.57079632679489661923;
  const double phase = std::cos(kTau * seconds / period);
  const double pos = std::sin(kPiHalf * phase) / 2.0 + 0.5;
  return overflow * pos;
}

// Where an overflowing label's left edge is drawn: left - (int) pos.
[[nodiscard]] inline float scrolled_left(float left, float overflow, std::int64_t now_ms) {
  const auto pos = static_cast<std::int32_t>(scroll_offset(static_cast<double>(overflow), now_ms));
  return left - static_cast<float>(pos);
}

// The visible scrollbar thumb, shared by painting and pointer input.
[[nodiscard]] inline std::optional<std::pair<float, float>> scrollbar_thumb(float top, float bottom,
                                                                            float content, float scroll) {
  const float height = bottom - top;
  if (content <= height) return std::nullopt;
  const float bar = std::floor(std::clamp(height * height / content, 32.0F, height - 8.0F));
  const float y = top + std::floor((scroll / (content - height)) * (height - bar));
  return std::pair{y, bar};
}

// AbstractScrollArea's scrolling of a list top..bottom holding content pixels.
struct Scroll {
  float amount = 0.0F;
  std::optional<float> held;

  [[nodiscard]] static float max_amount(float top, float bottom, float content) {
    return std::max(content - (bottom - top), 0.0F);
  }
  void clamp_to(float top, float bottom, float content) {
    amount = std::clamp(amount, 0.0F, max_amount(top, bottom, content));
  }
  void wheel(float delta, float rate, float top, float bottom, float content) {
    amount -= delta * rate;
    clamp_to(top, bottom, content);
  }
  bool press(std::pair<float, float> pos, float bar_x, float top, float bottom, float content) {
    const bool over = pos.first >= bar_x && pos.first <= bar_x + 6.0F && pos.second >= top && pos.second < bottom;
    if (over && max_amount(top, bottom, content) > 0.0F) {
      held = pos.second;
    } else {
      held.reset();
    }
    return held.has_value();
  }
  [[nodiscard]] bool is_held() const { return held.has_value(); }
  void drag(float y, float top, float bottom, float content) {
    if (!held) return;
    const float last = *held;
    const float max = max_amount(top, bottom, content);
    if (y < top) {
      amount = 0.0F;
    } else if (y > bottom) {
      amount = max;
    } else {
      const float height = bottom - top;
      const float bar = std::clamp(std::trunc(height * height / content), 32.0F, height - 8.0F);
      amount += (y - last) * std::max(max / (height - bar), 1.0F);
    }
    clamp_to(top, bottom, content);
    held = y;
  }
  void release() { held.reset(); }
};

// Slider value for a click at cx (AbstractSliderButton.setValueFromMouse).
[[nodiscard]] inline float slider_value(float x, float w, float cx) {
  return std::clamp((cx - (x + 4.0F)) / (w - 8.0F), 0.0F, 1.0F);
}

struct SliderSprites {
  const char* track = "gui/sprites/widget/slider";
  const char* handle = "gui/sprites/widget/slider_handle";
  [[nodiscard]] bool operator==(const SliderSprites&) const = default;
};

// AbstractSliderButton.getSprite/getHandleSprite.
[[nodiscard]] inline SliderSprites slider_sprites_ext(bool hover, bool active, bool focused,
                                                      bool can_change_value, bool dragging) {
  can_change_value = can_change_value || dragging;
  SliderSprites out;
  out.track = (active && focused && !can_change_value) ? "gui/sprites/widget/slider_highlighted"
                                                       : "gui/sprites/widget/slider";
  out.handle = (active && (hover || can_change_value)) ? "gui/sprites/widget/slider_handle_highlighted"
                                                       : "gui/sprites/widget/slider_handle";
  return out;
}

[[nodiscard]] inline SliderSprites slider_sprites(bool hover, bool active, bool dragging) {
  return slider_sprites_ext(hover, active, false, false, dragging);
}

// BelowOrAboveWidgetTooltipPositioner.positionTooltip.
[[nodiscard]] inline std::pair<std::int32_t, std::int32_t> focused_tooltip_position(
    std::pair<std::int32_t, std::int32_t> screen, std::array<std::int32_t, 4> rect,
    std::pair<std::int32_t, std::int32_t> size) {
  const auto [left, top, width, height] = rect;
  std::int32_t x = left + 3;
  std::int32_t y = top + height + 4;
  if (y + size.second + 3 > screen.second) {
    y = top - size.second - 4;
  }
  if (x + size.first > screen.first) {
    x = std::max(left + width - size.first - 3, 4);
  }
  return {x, y};
}

// tooltip_under_position: frame top left a pixel under the widget's bottom left.
[[nodiscard]] inline std::pair<float, float> tooltip_under_position(std::pair<float, float> screen,
                                                                    std::array<float, 4> rect,
                                                                    std::pair<float, float> size) {
  constexpr float kFrame = 4.0F;
  const auto [x, y, /*w*/ _, height] = rect;
  const float right = screen.first - size.first - kFrame;
  const float below = y + height + 1.0F + kFrame;
  const float top = (below + size.second + kFrame <= screen.second)
                        ? below
                        : (y - 1.0F - kFrame - size.second);
  return {std::max(std::min(x + kFrame, right), kFrame), std::max(top, kFrame)};
}

// MenuTooltipPositioner.getOffset.
[[nodiscard]] inline std::int32_t widget_offset(std::int32_t at, std::int32_t edge, std::int32_t height) {
  const std::uint32_t distance_u = static_cast<std::uint32_t>(std::abs(at - edge));
  const float distance = static_cast<float>(std::min(distance_u, static_cast<std::uint32_t>(height)));
  const float start = static_cast<float>(height - 3);
  const float value = start + distance / static_cast<float>(height) * (5.0F - start);
  return facile::core::jmath::round_f32(value);
}

// MenuTooltipPositioner.positionTooltip.
[[nodiscard]] inline std::pair<std::int32_t, std::int32_t> menu_tooltip_position(
    std::pair<std::int32_t, std::int32_t> screen, std::pair<std::int32_t, std::int32_t> cursor,
    std::array<std::int32_t, 4> rect, std::pair<std::int32_t, std::int32_t> size) {
  const auto [/*left*/ _, y, /*width*/ __, raw_height] = rect;
  const std::int32_t height = std::max(raw_height, 1);
  std::pair<std::int32_t, std::int32_t> pos{cursor.first + 12, cursor.second};
  if (pos.first + size.first > screen.first - 5) {
    pos.first = std::max(cursor.first - 12 - size.first, 9);
  }
  pos.second += 3;
  const std::int32_t below = size.second + 6;
  if (y + 2 * height + below <= screen.second - 5) {
    pos.second += widget_offset(pos.second, y, height);
  } else {
    pos.second -= below + widget_offset(pos.second, y + height, height);
  }
  return pos;
}

// Java String.length() is UTF-16 code units.
[[nodiscard]] inline std::size_t utf16_len(const std::string& s) {
  std::size_t units = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  while (i < s.size()) {
    unsigned char c = p[i];
    std::uint32_t cp = 0;
    std::size_t n = 1;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((p[i + 1] & 0x3F) << 6) | (p[i + 2] & 0x3F); n = 3; }
    else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((p[i + 1] & 0x3F) << 12) | ((p[i + 2] & 0x3F) << 6) | (p[i + 3] & 0x3F); n = 4; }
    units += (cp >= 0x10000) ? 2 : 1;
    i += n;
  }
  return units;
}

[[nodiscard]] inline std::size_t char_len(const std::string& s) {
  std::size_t count = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  while (i < s.size()) {
    unsigned char c = p[i];
    std::size_t n = 1;
    if (c < 0x80) n = 1;
    else if ((c & 0xE0) == 0xC0) n = 2;
    else if ((c & 0xF0) == 0xE0) n = 3;
    else if ((c & 0xF8) == 0xF0) n = 4;
    i += std::min(n, s.size() - i);
    ++count;
  }
  return count;
}

[[nodiscard]] inline std::size_t byte_index(const std::string& s, std::size_t chars) {
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  std::size_t ccount = 0;
  while (i < s.size() && ccount < chars) {
    unsigned char c = p[i];
    std::size_t n = 1;
    if (c < 0x80) n = 1;
    else if ((c & 0xE0) == 0xC0) n = 2;
    else if ((c & 0xF0) == 0xE0) n = 3;
    else if ((c & 0xF8) == 0xF0) n = 4;
    i += std::min(n, s.size() - i);
    ++ccount;
  }
  return i;
}

// Longest prefix of s that fits max UTF-16 code units without splitting a character.
[[nodiscard]] inline std::string utf16_prefix(const std::string& s, std::size_t max_units) {
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  std::size_t units = 0;
  while (i < s.size()) {
    unsigned char c = p[i];
    std::uint32_t cp = 0;
    std::size_t n = 1;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((p[i + 1] & 0x3F) << 6) | (p[i + 2] & 0x3F); n = 3; }
    else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((p[i + 1] & 0x3F) << 12) | ((p[i + 2] & 0x3F) << 6) | (p[i + 3] & 0x3F); n = 4; }
    const std::size_t u = (cp >= 0x10000) ? 2 : 1;
    if (units + u > max_units) return s.substr(0, i);
    units += u;
    i += n;
  }
  return s;
}

[[nodiscard]] inline std::vector<char32_t> utf8_to_codepoints(const std::string& s) {
  std::vector<char32_t> out;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  while (i < s.size()) {
    unsigned char c = p[i];
    std::uint32_t cp = 0;
    std::size_t n = 1;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((p[i + 1] & 0x3F) << 6) | (p[i + 2] & 0x3F); n = 3; }
    else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((p[i + 1] & 0x3F) << 12) | ((p[i + 2] & 0x3F) << 6) | (p[i + 3] & 0x3F); n = 4; }
    out.push_back(static_cast<char32_t>(cp));
    i += std::min(n, s.size() - i);
  }
  return out;
}

[[nodiscard]] inline std::string codepoints_to_utf8(const std::vector<char32_t>& cps) {
  std::string out;
  for (char32_t cp : cps) {
    if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
    else if (cp <= 0x7FF) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

[[nodiscard]] inline std::size_t word_position(const std::string& value, std::int32_t dir, std::size_t from) {
  auto chars = utf8_to_codepoints(value);
  std::size_t pos = std::min(from, chars.size());
  if (dir < 0) {
    while (pos > 0 && chars[pos - 1] == U' ') --pos;
    while (pos > 0 && chars[pos - 1] != U' ') --pos;
  } else {
    while (pos < chars.size() && chars[pos] != U' ') ++pos;
    while (pos < chars.size() && chars[pos] == U' ') ++pos;
  }
  return pos;
}

// Character.isWhitespace: Unicode spaces and line breaks but not NBSP-like, plus U+001C..U+001F.
[[nodiscard]] inline bool java_whitespace(char32_t c) {
  const bool is_ws = (c == U' ' || c == U'\t' || c == U'\n' || c == U'\r' || c == U'\f' || c == U'\x0B' ||
                      c == U'\u001C' || c == U'\u001D' || c == U'\u001E' || c == U'\u001F' ||
                      c == U'\u1680' || c == U'\u2000' || c == U'\u2001' || c == U'\u2002' ||
                      c == U'\u2003' || c == U'\u2004' || c == U'\u2005' || c == U'\u2006' ||
                      c == U'\u2008' || c == U'\u2009' || c == U'\u200A' || c == U'\u2028' ||
                      c == U'\u2029' || c == U'\u205F' || c == U'\u3000');
  const bool excluded = (c == U'\u0085' || c == U'\u00A0' || c == U'\u2007' || c == U'\u202F');
  return is_ws && !excluded;
}

[[nodiscard]] inline std::size_t multiline_word_position(const std::string& value, std::int32_t dir, std::size_t from) {
  auto chars = utf8_to_codepoints(value);
  if (chars.empty()) return 0;
  std::size_t pos = std::min(from, chars.size() - 1);
  if (dir < 0) {
    while (pos > 0 && java_whitespace(chars[pos - 1])) --pos;
    while (pos > 0 && !java_whitespace(chars[pos - 1])) --pos;
  } else {
    while (pos < chars.size() && !java_whitespace(chars[pos])) ++pos;
    while (pos < chars.size() && java_whitespace(chars[pos])) ++pos;
  }
  return pos;
}

[[nodiscard]] inline bool delete_words(std::string& value, std::int32_t dir) {
  const std::size_t len = char_len(value);
  const std::size_t to = word_position(value, dir, len);
  if (to == len) return false;
  value = value.substr(0, byte_index(value, to));
  return true;
}

} // namespace facile::ui::layout
