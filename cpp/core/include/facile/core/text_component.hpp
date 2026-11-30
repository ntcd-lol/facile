#pragma once

// Chat components: the kinds carried by horizon-protocol/src/text.rs (text,
// translate/fallback, score, selector, extra) with the styled spans and
// inheritance of horizon-client-core/src/text.rs. Plain rendering only: no
// NBT/JSON codec, hover/click events or font shaping here.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::core {

inline constexpr std::size_t kMaxText = std::size_t{1} << 20;
inline constexpr int kMaxTextDepth = 32;

using Language = std::unordered_map<std::string, std::string>;
using SelectorResolver = std::function<std::string(std::string_view)>;

enum class TextKind { literal, translatable, score, selector };

struct TextColor {
  char code;
  std::string_view name;
  std::uint32_t rgb;
};

// ChatFormatting colours, indexed by legacy code (0..9, a..f).
inline constexpr std::array<TextColor, 16> kTextColors{{
    {'0', "black", 0x000000},       {'1', "dark_blue", 0x0000AA},
    {'2', "dark_green", 0x00AA00},  {'3', "dark_aqua", 0x00AAAA},
    {'4', "dark_red", 0xAA0000},    {'5', "dark_purple", 0xAA00AA},
    {'6', "gold", 0xFFAA00},        {'7', "gray", 0xAAAAAA},
    {'8', "dark_gray", 0x555555},   {'9', "blue", 0x5555FF},
    {'a', "green", 0x55FF55},       {'b', "aqua", 0x55FFFF},
    {'c', "red", 0xFF5555},         {'d', "light_purple", 0xFF55FF},
    {'e', "yellow", 0xFFFF55},      {'f', "white", 0xFFFFFF},
}};

inline constexpr std::uint32_t kColorBlack = 0x000000u;
inline constexpr std::uint32_t kColorDarkBlue = 0x0000AAu;
inline constexpr std::uint32_t kColorDarkGreen = 0x00AA00u;
inline constexpr std::uint32_t kColorDarkAqua = 0x00AAAAu;
inline constexpr std::uint32_t kColorDarkRed = 0xAA0000u;
inline constexpr std::uint32_t kColorDarkPurple = 0xAA00AAu;
inline constexpr std::uint32_t kColorGold = 0xFFAA00u;
inline constexpr std::uint32_t kColorGray = 0xAAAAAAu;
inline constexpr std::uint32_t kColorDarkGray = 0x555555u;
inline constexpr std::uint32_t kColorBlue = 0x5555FFu;
inline constexpr std::uint32_t kColorGreen = 0x55FF55u;
inline constexpr std::uint32_t kColorAqua = 0x55FFFFu;
inline constexpr std::uint32_t kColorRed = 0xFF5555u;
inline constexpr std::uint32_t kColorLightPurple = 0xFF55FFu;
inline constexpr std::uint32_t kColorYellow = 0xFFFF55u;
inline constexpr std::uint32_t kColorWhite = 0xFFFFFFu;

[[nodiscard]] inline std::optional<std::uint32_t> named_color(std::string_view name) {
  for (const TextColor& c : kTextColors) {
    if (c.name == name) return c.rgb;
  }
  return std::nullopt;
}

// Style.Serializer: a named colour, else #RRGGBB.
[[nodiscard]] inline std::string color_name(std::uint32_t rgb) {
  for (const TextColor& c : kTextColors) {
    if (c.rgb == rgb) return std::string(c.name);
  }
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out = "#";
  for (int shift = 20; shift >= 0; shift -= 4) {
    out.push_back(kHex[(rgb >> shift) & 0xFu]);
  }
  return out;
}

// None means "inherit" (Style.applyTo); Some(false) explicitly overrides.
struct TextStyle {
  std::optional<std::uint32_t> color;
  std::optional<bool> bold;
  std::optional<bool> italic;
  std::optional<bool> underlined;
  std::optional<bool> strikethrough;
  std::optional<bool> obfuscated;

  [[nodiscard]] static TextStyle with_color(std::uint32_t rgb) {
    TextStyle s;
    s.color = rgb;
    return s;
  }

  void inherit(const TextStyle& base) {
    if (!color) color = base.color;
    if (!bold) bold = base.bold;
    if (!italic) italic = base.italic;
    if (!underlined) underlined = base.underlined;
    if (!strikethrough) strikethrough = base.strikethrough;
    if (!obfuscated) obfuscated = base.obfuscated;
  }

  [[nodiscard]] bool is_bold() const { return bold == std::optional<bool>(true); }
  [[nodiscard]] bool is_italic() const { return italic == std::optional<bool>(true); }
};

// s appended as far as kMaxText allows, cut at a UTF-8 character boundary.
inline void push_capped(std::string& out, std::string_view s) {
  const std::size_t room = kMaxText - (out.size() < kMaxText ? out.size() : kMaxText);
  if (s.size() <= room) {
    out.append(s);
    return;
  }
  std::size_t end = room;
  while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0u) == 0x80u) --end;
  out.append(s.substr(0, end));
}

// TranslatableContents.decomposeTemplate: %s, %n$s and %%. A malformed
// specifier drops itself (and any digits); a missing argument is empty.
inline std::string format_java(std::string_view pattern, const std::vector<std::string>& args) {
  std::string out;
  std::size_t next = 0;
  std::size_t i = 0;
  while (i < pattern.size()) {
    if (out.size() >= kMaxText) break;
    if (pattern[i] != '%') {
      out.push_back(pattern[i++]);
      continue;
    }
    ++i;
    std::string digits;
    while (i < pattern.size() && pattern[i] >= '0' && pattern[i] <= '9') {
      digits.push_back(pattern[i++]);
    }
    if (digits.empty() && i < pattern.size() && pattern[i] == '%') {
      out.push_back('%');
      ++i;
      continue;
    }
    if (!digits.empty() && i < pattern.size() && pattern[i] == '$') {
      ++i;  // past '$'
      const bool have = i < pattern.size();
      const char conversion = have ? pattern[i] : '\0';
      if (have) ++i;
      if (have && conversion == 's') {
        std::size_t parsed = 0;  // usize::unwrap_or(1), then saturating_sub(1).
        bool ok = true;
        for (char d : digits) {
          const std::size_t digit = static_cast<std::size_t>(d - '0');
          if (parsed > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
            ok = false;
            break;
          }
          parsed = parsed * 10 + digit;
        }
        const std::size_t index = ok && parsed > 0 ? parsed - 1 : 0;
        push_capped(out, index < args.size() ? std::string_view(args[index]) : std::string_view{});
      }
      continue;
    }
    if (digits.empty() && i < pattern.size() && pattern[i] == 's') {
      push_capped(out, next < args.size() ? std::string_view(args[next]) : std::string_view{});
      ++next;
      ++i;
      continue;
    }
    if (i == pattern.size()) {
      out.push_back('%');
      continue;
    }
    out.push_back('%');
    out.append(digits);
    out.push_back(pattern[i++]);
  }
  return out;
}

class TextComponent {
 public:
  TextComponent() = default;

  static TextComponent literal(std::string text) {
    TextComponent c;
    c.text_ = std::move(text);
    return c;
  }
  static TextComponent translatable(std::string key, std::vector<TextComponent> args = {}) {
    TextComponent c;
    c.kind_ = TextKind::translatable;
    c.text_ = std::move(key);
    c.args_ = std::move(args);
    return c;
  }
  // Component.translatableWithFallback: the fallback is a template, not a key.
  static TextComponent translatable(std::string key, std::string fallback,
                                    std::vector<TextComponent> args = {}) {
    TextComponent c = translatable(std::move(key), std::move(args));
    c.fallback_ = std::move(fallback);
    return c;
  }
  // A score has a holder name and objective; a resolved value replaces the
  // holder in plain text (the network fallback renders the name itself).
  static TextComponent score(std::string name, std::string objective,
                             std::optional<std::string> value = std::nullopt) {
    TextComponent c;
    c.kind_ = TextKind::score;
    c.text_ = std::move(name);
    c.objective_ = std::move(objective);
    c.score_value_ = std::move(value);
    return c;
  }
  static TextComponent selector(std::string pattern) {
    TextComponent c;
    c.kind_ = TextKind::selector;
    c.text_ = std::move(pattern);
    return c;
  }

  [[nodiscard]] TextKind kind() const noexcept { return kind_; }
  [[nodiscard]] std::string_view text() const noexcept { return text_; }
  [[nodiscard]] std::string_view objective() const noexcept { return objective_; }
  [[nodiscard]] bool has_fallback() const noexcept { return fallback_.has_value(); }
  [[nodiscard]] std::string_view fallback() const noexcept {
    return fallback_ ? std::string_view(*fallback_) : std::string_view{};
  }
  [[nodiscard]] std::optional<std::string_view> value() const noexcept {
    if (!score_value_) return std::nullopt;
    return std::string_view(*score_value_);
  }
  [[nodiscard]] const std::vector<TextComponent>& arguments() const noexcept { return args_; }
  [[nodiscard]] const TextStyle& style() const noexcept { return style_; }
  [[nodiscard]] const std::vector<TextComponent>& siblings() const noexcept { return siblings_; }

  // MutableComponent.withStyle on a parent: fills unset fields here, in
  // translation arguments and in siblings appended so far.
  TextComponent& with_style(const TextStyle& style) {
    style_.inherit(style);
    for (TextComponent& arg : args_) arg.with_style(style);
    for (TextComponent& sibling : siblings_) sibling.with_style(style);
    return *this;
  }
  // MutableComponent.append: a sibling, not a style change on the receiver.
  TextComponent& append(TextComponent sibling) {
    siblings_.push_back(std::move(sibling));
    return *this;
  }

  [[nodiscard]] std::string plain() const { return plain(Language{}); }
  [[nodiscard]] std::string plain(const Language& lang) const {
    static const SelectorResolver kNoResolver;
    return plain(lang, kNoResolver);
  }
  [[nodiscard]] std::string plain(const Language& lang, const SelectorResolver& resolve) const {
    std::string out;
    append_plain(*this, lang, resolve, out, 0);
    return out;
  }

 private:
  static void append_plain(const TextComponent& c, const Language& lang,
                           const SelectorResolver& resolve, std::string& out, int depth) {
    if (depth > kMaxTextDepth || out.size() >= kMaxText) return;
    switch (c.kind_) {
      case TextKind::literal:
        push_capped(out, c.text_);
        break;
      case TextKind::translatable: {
        const auto found = lang.find(c.text_);
        const std::string_view pattern = found != lang.end() ? std::string_view(found->second)
                                         : c.fallback_        ? std::string_view(*c.fallback_)
                                                              : std::string_view(c.text_);
        std::vector<std::string> rendered;
        rendered.reserve(c.args_.size());
        for (const TextComponent& arg : c.args_) {
          std::string s;
          append_plain(arg, lang, resolve, s, depth + 1);
          rendered.push_back(std::move(s));
        }
        push_capped(out, format_java(pattern, rendered));
        break;
      }
      case TextKind::score:
        push_capped(out, c.score_value_ ? std::string_view(*c.score_value_)
                                        : std::string_view(c.text_));
        break;
      case TextKind::selector:
        if (resolve) {
          push_capped(out, resolve(c.text_));
        } else {
          push_capped(out, c.text_);
        }
        break;
    }
    for (const TextComponent& sibling : c.siblings_) {
      append_plain(sibling, lang, resolve, out, depth + 1);
    }
  }

  TextKind kind_ = TextKind::literal;
  std::string text_;
  std::string objective_;
  std::optional<std::string> fallback_;
  std::optional<std::string> score_value_;
  std::vector<TextComponent> args_;
  std::vector<TextComponent> siblings_;
  TextStyle style_;
};

}  // namespace facile::core
