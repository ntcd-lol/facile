#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/nbt.hpp"

namespace facile::world {

using facile::core::nbt::Tag;

// Rust ItemInfo, reduced to the field durability reads.
struct ItemDurabilityInfo {
  std::uint32_t max_damage = 0;
};

// Rust StackData's preserved components plus the explicit-DAMAGE flag.
struct StackDurabilityData {
  bool explicit_zero_damage = false;
  std::vector<std::pair<std::string, Tag>> other_components;

  [[nodiscard]] const Tag* other(std::string_view id) const {
    for (const auto& [key, value] : other_components) {
      if (std::string_view(key) == id) return &value;
    }
    return nullptr;
  }

  void set_other(std::string id, std::optional<Tag> value) {
    auto it = std::remove_if(other_components.begin(), other_components.end(),
                             [&id](const auto& entry) { return entry.first == id; });
    other_components.erase(it, other_components.end());
    if (value) other_components.emplace_back(std::move(id), std::move(*value));
    std::sort(other_components.begin(), other_components.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
  }
};

// Rust ItemStack, reduced to the fields durability reads.
struct DurabilityStack {
  std::string item;
  std::uint32_t count = 1;
  std::uint32_t damage = 0;
  std::optional<StackDurabilityData> extra;

  [[nodiscard]] const StackDurabilityData* data() const {
    return extra ? &*extra : nullptr;
  }
};

// Rust Items, reduced to the prototype lookup durability reads.
class DurabilityItems {
 public:
  void insert(std::string id, std::uint32_t max_damage) {
    items_.insert_or_assign(std::move(id), ItemDurabilityInfo{max_damage});
  }

  [[nodiscard]] const ItemDurabilityInfo* get(const std::string& id) const {
    const auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
  }

 private:
  std::unordered_map<std::string, ItemDurabilityInfo> items_;
};

namespace detail {

inline std::int32_t saturating_int(double value) {
  if (std::isnan(value)) return 0;
  if (value >= 2147483648.0) return std::numeric_limits<std::int32_t>::max();
  if (value <= -2147483648.0) return std::numeric_limits<std::int32_t>::min();
  return static_cast<std::int32_t>(value);
}

// Numeric-tag view matching dynamic::as_int: long wraps, float/double saturate like Rust casts.
inline std::int32_t as_int(const Tag* tag, std::int32_t fallback) {
  if (!tag) return fallback;
  const auto& value = tag->value;
  if (const auto* v = std::get_if<std::int8_t>(&value)) return static_cast<std::int32_t>(*v);
  if (const auto* v = std::get_if<std::int16_t>(&value)) return static_cast<std::int32_t>(*v);
  if (const auto* v = std::get_if<std::int32_t>(&value)) return *v;
  if (const auto* v = std::get_if<std::int64_t>(&value)) {
    const std::uint64_t low = static_cast<std::uint64_t>(*v) & 0xFFFFFFFFull;
    if (low < 0x80000000ull) return static_cast<std::int32_t>(low);
    return static_cast<std::int32_t>(static_cast<std::int64_t>(low) - 0x100000000ll);
  }
  if (const auto* v = std::get_if<float>(&value)) return saturating_int(static_cast<double>(*v));
  if (const auto* v = std::get_if<double>(&value)) return saturating_int(*v);
  return fallback;
}

}  // namespace detail

inline std::uint32_t stack_max_damage(const DurabilityItems& items, const DurabilityStack& stack) {
  if (stack.count == 0 || stack.item == "minecraft:air") return 0;
  const StackDurabilityData* data = stack.data();
  const auto component = [data](std::string_view id) -> const Tag* {
    return data ? data->other(id) : nullptr;
  };
  if (component("!minecraft:max_damage") || component("!minecraft:damage") ||
      component("minecraft:unbreakable")) {
    return 0;
  }
  const ItemDurabilityInfo* info = items.get(stack.item);
  const std::uint32_t prototype_max = info ? info->max_damage : 0;
  // An explicit zero DAMAGE is distinct from no DAMAGE component at all.
  const bool has_damage =
      prototype_max > 0 || stack.damage > 0 || (data && data->explicit_zero_damage);
  if (!has_damage) return 0;
  const Tag* max_damage = component("minecraft:max_damage");
  if (!max_damage) return prototype_max;
  const std::int32_t value = detail::as_int(max_damage, 0);
  return value > 0 ? static_cast<std::uint32_t>(value) : 0;
}

inline std::uint32_t mining_damage_capacity(const DurabilityItems& items,
                                            const DurabilityStack& stack) {
  return stack_max_damage(items, stack);
}

}  // namespace facile::world
