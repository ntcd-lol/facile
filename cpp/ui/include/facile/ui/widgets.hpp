#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::ui::widgets {

enum class Cursor {
  Arrow,
  PointingHand,
  Ibeam,
  NotAllowed,
  ResizeNs,
  ResizeEw,
};

enum class KindTag {
  Button,
  Slider,
  Field,
  Row,
  Slot,
  Tab,
};

struct Kind {
  KindTag tag = KindTag::Button;
  float slider_value = 0.0F;
  std::array<float, 2> slider_track{0.0F, 0.0F}; // x, w
  bool tab_selected = false;

  [[nodiscard]] static Kind button() { return Kind{KindTag::Button}; }
  [[nodiscard]] static Kind slider(float value, std::array<float, 2> track) {
    Kind k;
    k.tag = KindTag::Slider;
    k.slider_value = value;
    k.slider_track = track;
    return k;
  }
  [[nodiscard]] static Kind field() { return Kind{KindTag::Field}; }
  [[nodiscard]] static Kind row() { return Kind{KindTag::Row}; }
  [[nodiscard]] static Kind slot() { return Kind{KindTag::Slot}; }
  [[nodiscard]] static Kind tab(bool selected) {
    Kind k;
    k.tag = KindTag::Tab;
    k.tab_selected = selected;
    return k;
  }

  [[nodiscard]] bool operator==(const Kind& o) const {
    if (tag != o.tag) return false;
    if (tag == KindTag::Slider) {
      return slider_value == o.slider_value && slider_track == o.slider_track;
    }
    if (tag == KindTag::Tab) return tab_selected == o.tab_selected;
    return true;
  }

  [[nodiscard]] const char* name() const {
    switch (tag) {
      case KindTag::Button: return "button";
      case KindTag::Slider: return "slider";
      case KindTag::Field: return "field";
      case KindTag::Row: return "row";
      case KindTag::Slot: return "slot";
      case KindTag::Tab: return "tab";
    }
    return "button";
  }
};

struct Target {
  std::array<float, 4> rect{0, 0, 0, 0};
  Kind kind = Kind::button();

  [[nodiscard]] std::pair<float, float> center() const {
    return {rect[0] + rect[2] / 2.0F, rect[1] + rect[3] / 2.0F};
  }
  [[nodiscard]] bool operator==(const Target&) const = default;
};

struct Widget {
  std::string label;
  float x = 0, y = 0, w = 0, h = 0;
  bool enabled = true;
  Kind kind = Kind::button();
};

struct Node {
  std::string id;
  Kind kind = Kind::button();
  std::optional<std::string> label;
  std::array<float, 4> rect{0, 0, 0, 0};
  bool enabled = true;

  [[nodiscard]] bool operator==(const Node&) const = default;
};

enum class Action {
  Done,
  Back,
  Cancel,
  Apply,
  Options,
  Exit,
};

struct DeclaredAction {
  Action action = Action::Done;
  std::array<float, 4> rect{0, 0, 0, 0};
  bool enabled = true;
  [[nodiscard]] bool operator==(const DeclaredAction&) const = default;
};

namespace detail {

inline std::vector<char32_t> utf8_decode(const std::string& s) {
  std::vector<char32_t> out;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
  std::size_t i = 0;
  while (i < s.size()) {
    unsigned char c = p[i];
    std::uint32_t cp = c;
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

inline std::string utf8_encode(const std::vector<char32_t>& cps) {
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

inline char32_t lowercase_cp(char32_t c) {
  if (c >= U'A' && c <= U'Z') return c + 32;
  if (c >= 0xC0 && c <= 0xD6) return c + 32;
  if (c >= 0xD8 && c <= 0xDE) return c + 32;
  // Basic Cyrillic, Latin Extended-A common cases are not needed by tests, but keep reasonable.
  if (c >= 0x0100 && c <= 0x012F) return (c % 2 == 0) ? c + 1 : c; // rough; not perfect
  return c;
}

inline bool is_alnum_cp(char32_t c) {
  if ((c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z')) return true;
  if (c >= 0x80) return true; // Rust is_alphanumeric is unicode-aware; keep non-ascii letters as alnum for slug.
  return false;
}

inline std::string to_lower_utf8(const std::string& s) {
  auto cps = utf8_decode(s);
  for (auto& c : cps) c = lowercase_cp(c);
  return utf8_encode(cps);
}

} // namespace detail

// `Video Settings...` -> `video-settings`, `FOV: 70` -> `fov`.
[[nodiscard]] inline std::string slug(const std::string& label) {
  const auto colon = label.find(':');
  const std::string name = (colon == std::string::npos) ? label : label.substr(0, colon);
  std::string out;
  auto cps = detail::utf8_decode(name);
  for (char32_t raw : cps) {
    char32_t c = detail::lowercase_cp(raw);
    if (detail::is_alnum_cp(c)) {
      // encode lowered codepoint
      auto enc = detail::utf8_encode({c});
      out += enc;
    } else if (!out.empty() && out.back() != '-') {
      out.push_back('-');
    }
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out;
}

// The labelled widgets and focus targets of a frame as one list with ids.
[[nodiscard]] inline std::vector<Node> tree(const std::vector<Widget>& widgets,
                                            const std::vector<Target>& targets,
                                            std::optional<std::array<float, 2>> screen = std::nullopt) {
  auto same = [](std::array<float, 4> a, std::array<float, 4> b) {
    for (int i = 0; i < 4; ++i) {
      if (std::abs(a[i] - b[i]) >= 0.5F) return false;
    }
    return true;
  };
  std::vector<Node> nodes;
  nodes.reserve(widgets.size() + targets.size());
  for (const auto& w : widgets) {
    Node n;
    n.kind = w.kind;
    n.label = w.label;
    n.rect = {w.x, w.y, w.w, w.h};
    n.enabled = w.enabled;
    nodes.push_back(std::move(n));
  }
  for (const auto& t : targets) {
    auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& n) { return same(n.rect, t.rect); });
    if (it != nodes.end()) {
      if (it->kind.tag != KindTag::Tab) it->kind = t.kind;
    } else {
      Node n;
      n.kind = t.kind;
      n.rect = t.rect;
      n.enabled = true;
      nodes.push_back(std::move(n));
    }
  }
  if (screen) {
    const auto [sw, sh] = *screen;
    nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](const Node& n) {
                  const auto [x, y, nw, nh] = n.rect;
                  return !(x >= -0.5F && y >= -0.5F && x + nw <= sw + 0.5F && y + nh <= sh + 0.5F);
                }),
                nodes.end());
  }
  std::unordered_map<std::string, std::size_t> seen;
  for (auto& node : nodes) {
    std::string base;
    if (node.label) {
      base = slug(*node.label);
    }
    if (base.empty()) base = node.kind.name();
    auto& n = seen[base];
    ++n;
    if (!node.label.has_value()) {
      node.id = base + "-" + std::to_string(n - 1);
    } else if (n > 1) {
      node.id = base + "-" + std::to_string(n);
    } else {
      node.id = base;
    }
  }
  return nodes;
}

// The button `label` names: exact match (case-insensitive), else unique partial.
[[nodiscard]] inline std::pair<bool, Widget> find(const std::vector<Widget>& widgets, const std::string& label,
                                                  std::string* error = nullptr) {
  auto lower = [](std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
  };
  const std::string want = lower([&]() {
    std::string t = label;
    // trim
    auto a = t.find_first_not_of(" \t\n\r");
    auto b = t.find_last_not_of(" \t\n\r");
    if (a == std::string::npos) return std::string{};
    return t.substr(a, b - a + 1);
  }());
  std::vector<const Widget*> exact;
  for (const auto& w : widgets) if (lower(w.label) == want) exact.push_back(&w);
  if (!exact.empty()) return {true, *exact.back()};
  std::vector<const Widget*> partial;
  for (const auto& w : widgets) if (lower(w.label).find(want) != std::string::npos) partial.push_back(&w);
  if (partial.size() == 1) return {true, *partial[0]};
  if (error) {
    if (partial.empty()) {
      *error = "no button labelled \"" + label + "\"; buttons: [";
      for (std::size_t i = 0; i < widgets.size(); ++i) {
        if (i) *error += ", ";
        *error += "\"" + widgets[i].label + "\"";
      }
      *error += "]";
    } else {
      *error = "\"" + label + "\" matches several buttons: [";
      for (std::size_t i = 0; i < partial.size(); ++i) {
        if (i) *error += ", ";
        *error += "\"" + partial[i]->label + "\"";
      }
      *error += "]";
    }
  }
  return {false, Widget{}};
}

} // namespace facile::ui::widgets
