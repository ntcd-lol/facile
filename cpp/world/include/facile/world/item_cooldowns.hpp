#pragma once

// Port of horizon-items::cooldowns (ItemCooldowns / UseCooldown).
// The JSON reader handles the flat component object only; no serde dependency.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/nbt.hpp"

namespace facile::world {

namespace detail {

// Rust i32 wrapping arithmetic, without signed overflow.
[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

using TagStorage = core::nbt::Tag::Storage;
using TagCompound = core::nbt::Compound;

[[nodiscard]] inline const core::nbt::Tag* tag_member(const core::nbt::Tag& tag, std::string_view key) {
  const auto* compound = std::get_if<std::shared_ptr<TagCompound>>(&tag.value);
  if (compound == nullptr || *compound == nullptr) return nullptr;
  const auto& map = **compound;
  auto it = map.find(std::string(key));
  return it == map.end() ? nullptr : &it->second;
}

// NbtOps.getNumberValue / Number::float_value: long and double cast straight
// to f32; the other numeric tags pass through f64.
[[nodiscard]] inline std::optional<float> as_number(const core::nbt::Tag& tag) {
  return std::visit(
      [](const auto& value) -> std::optional<float> {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, std::int8_t> || std::is_same_v<T, std::int16_t> ||
                      std::is_same_v<T, std::int32_t>) {
          return static_cast<float>(static_cast<double>(value));
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
          return static_cast<float>(value);
        } else if constexpr (std::is_same_v<T, float>) {
          return value;
        } else if constexpr (std::is_same_v<T, double>) {
          return static_cast<float>(value);
        } else {
          return std::nullopt;
        }
      },
      tag.value);
}

inline void skip_ws(std::string_view s, std::size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

inline std::optional<std::string> parse_json_string(std::string_view s, std::size_t& i) {
  if (i >= s.size() || s[i] != '"') return std::nullopt;
  ++i;
  std::string out;
  while (i < s.size()) {
    char c = s[i++];
    if (c == '"') return out;
    if (c != '\\') { out.push_back(c); continue; }
    if (i >= s.size()) return std::nullopt;
    char e = s[i++];
    switch (e) {
    case '"': out.push_back('"'); break;
    case '\\': out.push_back('\\'); break;
    case '/': out.push_back('/'); break;
    case 'n': out.push_back('\n'); break;
    case 't': out.push_back('\t'); break;
    default: return std::nullopt; // no \u escapes in this reader
    }
  }
  return std::nullopt;
}

inline bool skip_json_value(std::string_view s, std::size_t& i) {
  skip_ws(s, i);
  if (i >= s.size()) return false;
  if (s[i] == '"') return parse_json_string(s, i).has_value();
  if (s[i] == '{' || s[i] == '[') {
    const char open = s[i], close = s[i] == '{' ? '}' : ']';
    int depth = 0;
    while (i < s.size()) {
      const char c = s[i++];
      if (c == open) ++depth;
      else if (c == close && --depth == 0) return true;
      else if (c == '"' && !parse_json_string(s, i)) return false;
    }
    return false;
  }
  const std::size_t start = i;
  while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n') ++i;
  return i > start;
}

} // namespace detail

/// A stack's `minecraft:use_cooldown` component.
struct UseCooldown {
  float seconds = 0.0f;
  std::optional<std::string> group; // cooldown_group; else the item id

  friend bool operator==(const UseCooldown&, const UseCooldown&) = default;

  /// `UseCooldown.ticks`: `(seconds * 20.0) as i32` (Rust's saturating cast).
  [[nodiscard]] std::int32_t ticks() const noexcept {
    const float total = seconds * 20.0f;
    if (std::isnan(total) || total <= 0.0f) return 0;
    if (total >= 2147483648.0f) return std::numeric_limits<std::int32_t>::max();
    return static_cast<std::int32_t>(total);
  }

  /// The component as `items.json` holds it (flat-object JSON subset).
  [[nodiscard]] static std::optional<UseCooldown> from_json(std::string_view s) {
    std::size_t i = 0;
    detail::skip_ws(s, i);
    if (i >= s.size() || s[i++] != '{') return std::nullopt;
    std::optional<float> seconds;
    std::optional<std::string> group;
    while (true) {
      detail::skip_ws(s, i);
      if (i < s.size() && s[i] == '}') break;
      auto key = detail::parse_json_string(s, i);
      if (!key) return std::nullopt;
      detail::skip_ws(s, i);
      if (i >= s.size() || s[i++] != ':') return std::nullopt;
      detail::skip_ws(s, i);
      if (*key == "seconds" && i < s.size() &&
          ((s[i] >= '0' && s[i] <= '9') || s[i] == '-' || s[i] == '+')) {
        const std::size_t start = i;
        while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '-' || s[i] == '+' ||
                                s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
        const std::string token(s.substr(start, i - start));
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size()) return std::nullopt;
        seconds = static_cast<float>(value);
      } else if (*key == "cooldown_group" && i < s.size() && s[i] == '"') {
        group = detail::parse_json_string(s, i);
        if (!group) return std::nullopt;
      } else if (!detail::skip_json_value(s, i)) {
        return std::nullopt;
      }
      detail::skip_ws(s, i);
      if (i < s.size() && s[i] == ',') { ++i; continue; }
      if (i < s.size() && s[i] == '}') break;
      return std::nullopt;
    }
    if (i < s.size() && s[i] == '}') ++i;
    detail::skip_ws(s, i);
    if (i != s.size() || !seconds) return std::nullopt;
    return UseCooldown{*seconds, std::move(group)};
  }

  /// The component as a stack's saved `components` holds it.
  [[nodiscard]] static std::optional<UseCooldown> from_tag(const core::nbt::Tag& tag) {
    const auto* compound = std::get_if<std::shared_ptr<detail::TagCompound>>(&tag.value);
    if (compound == nullptr || *compound == nullptr) return std::nullopt;
    const core::nbt::Tag* seconds_tag = detail::tag_member(tag, "seconds");
    if (seconds_tag == nullptr) return std::nullopt;
    auto seconds = detail::as_number(*seconds_tag);
    if (!seconds) return std::nullopt;
    std::optional<std::string> group;
    if (const core::nbt::Tag* g = detail::tag_member(tag, "cooldown_group")) {
      if (const auto* text = std::get_if<std::string>(&g->value)) group = *text;
    }
    return UseCooldown{*seconds, std::move(group)};
  }
};

// Minimal stand-in for StackData: `extra` carries the stack's "other"
// components as an NBT compound, which is what `data().other(...)` reads.
struct ItemStack {
  std::string item;
  std::uint32_t count = 1;
  std::uint32_t damage = 0;
  std::optional<core::nbt::Tag> extra;

  [[nodiscard]] const core::nbt::Tag* data() const noexcept { return extra ? &*extra : nullptr; }
};

struct ItemInfo {
  std::optional<UseCooldown> use_cooldown;
};

/// The component a stack carries: its own patch first, then the item default.
[[nodiscard]] inline std::optional<UseCooldown> component(const ItemStack& stack, const UseCooldown* default_value) {
  if (const core::nbt::Tag* data = stack.data()) {
    if (const core::nbt::Tag* patch = detail::tag_member(*data, "minecraft:use_cooldown")) {
      if (auto parsed = UseCooldown::from_tag(*patch)) return parsed;
    }
  }
  return default_value == nullptr ? std::nullopt : std::optional<UseCooldown>(*default_value);
}

/// `ItemCooldowns.getCooldownGroup`: the component's group, else the item id.
[[nodiscard]] inline std::string group(const ItemStack& stack, const UseCooldown* default_value) {
  auto c = component(stack, default_value);
  return c && c->group ? *c->group : stack.item;
}

/// `ItemCooldowns`: start/end ticks by group and the tick counter.
class Cooldowns {
public:
  /// `getCooldownPercent`: what is left of the entry, from 1 to 0.
  [[nodiscard]] float percent(std::string_view name, float partial_tick) const {
    auto it = entries_.find(std::string(name));
    if (it == entries_.end()) return 0.0f;
    const auto [start, end] = it->second;
    const float duration = static_cast<float>(detail::wrapping_sub(end, start));
    const float remaining = static_cast<float>(end) - (static_cast<float>(tick_count_) + partial_tick);
    return std::clamp(remaining / duration, 0.0f, 1.0f);
  }

  /// `isOnCooldown`: whether the group still has time to run.
  [[nodiscard]] bool is_on_cooldown(std::string_view name) const { return percent(name, 0.0f) > 0.0f; }

  /// `addCooldown`.
  void add(std::string name, std::int32_t ticks) {
    entries_[std::move(name)] = {tick_count_, detail::wrapping_add(tick_count_, ticks)};
  }

  /// `ItemCooldowns.tick`: advance the counter, then hand back ended groups.
  std::vector<std::string> tick() {
    tick_count_ = detail::wrapping_add(tick_count_, 1);
    std::vector<std::string> done;
    for (auto it = entries_.begin(); it != entries_.end();) {
      if (it->second.second <= tick_count_) {
        done.push_back(it->first);
        it = entries_.erase(it);
      } else {
        ++it;
      }
    }
    return done;
  }

  /// `removeCooldown`.
  void remove(std::string_view name) { entries_.erase(std::string(name)); }
  [[nodiscard]] bool is_empty() const noexcept { return entries_.empty(); }

private:
  std::int32_t tick_count_ = 0;
  std::unordered_map<std::string, std::pair<std::int32_t, std::int32_t>> entries_;
};

} // namespace facile::world
