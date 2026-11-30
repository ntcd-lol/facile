#pragma once

#include <functional>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

#include "facile/core/nbt.hpp"
#include "facile/core/ticks.hpp"

namespace facile::world {

enum class TickKind { Block, Fluid };

[[nodiscard]] constexpr std::string_view tick_kind_field(TickKind k) { return k == TickKind::Block ? "block_ticks" : "fluid_ticks"; }

// Saved scheduled tick list, ported from horizon-world tick_data.rs.
[[nodiscard]] inline std::vector<facile::core::SavedTick> read_tick_list(const facile::core::nbt::Tag& tag,
                                                                        const std::function<std::optional<facile::core::TickTypeId>(const std::string&)>& resolve) {
  using namespace facile::core::nbt;
  auto* list = tag.as_list();
  if (!list) throw std::invalid_argument("saved ticks are not a list");
  std::vector<facile::core::SavedTick> out;
  for (const Tag& entry : *list) {
    const Tag* i = entry.get("i");
    if (!i || i->type() != Type::String) throw std::invalid_argument("saved tick is missing type name");
    auto kind = resolve(std::get<std::string>(i->value));
    if (!kind) throw std::invalid_argument("unknown saved tick type");
    auto num = [&](const char* key) -> std::int32_t {
      const Tag* v = entry.get(key);
      if (!v) throw std::invalid_argument("saved tick is missing number");
      if (auto* x = std::get_if<std::int8_t>(&v->value)) return *x;
      if (auto* x = std::get_if<std::int16_t>(&v->value)) return *x;
      if (auto* x = std::get_if<std::int32_t>(&v->value)) return *x;
      if (auto* x = std::get_if<std::int64_t>(&v->value)) return static_cast<std::int32_t>(*x);
      if (auto* x = std::get_if<float>(&v->value)) return static_cast<std::int32_t>(*x);
      if (auto* x = std::get_if<double>(&v->value)) return static_cast<std::int32_t>(*x);
      throw std::invalid_argument("saved tick is missing number");
    };
    out.push_back(facile::core::SavedTick{*kind, facile::core::BlockPos{num("x"), num("y"), num("z")}, num("t"),
                                          facile::core::tick_priority_by_value(num("p"))});
  }
  return out;
}

[[nodiscard]] inline facile::core::nbt::Tag write_tick_list(const std::vector<facile::core::SavedTick>& ticks,
                                                            const std::function<std::optional<std::string>(facile::core::TickTypeId)>& name) {
  using namespace facile::core::nbt;
  List entries;
  for (const auto& t : ticks) {
    auto n = name(t.kind);
    if (!n) throw std::invalid_argument("unknown saved tick type ID");
    Compound c;
    c["i"] = Tag::string(*n);
    c["x"] = Tag::int_(t.pos.x); c["y"] = Tag::int_(t.pos.y); c["z"] = Tag::int_(t.pos.z);
    c["t"] = Tag::int_(t.delay); c["p"] = Tag::int_(static_cast<std::int32_t>(t.priority));
    entries.push_back(Tag::compound(std::move(c)));
  }
  return Tag::list(std::move(entries));
}

} // namespace facile::world
