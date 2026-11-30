#include "facile/world/item_cooldowns.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using facile::core::nbt::Compound;
using facile::core::nbt::Tag;

Tag compound(std::vector<std::pair<std::string, Tag>> entries) {
  Tag tag = Tag::compound();
  auto& map = *std::get<std::shared_ptr<Compound>>(tag.value);
  for (auto& [key, value] : entries) map[key] = std::move(value);
  return tag;
}

bool close(float a, float b) { return std::fabs(a - b) < 1e-6f; }

} // namespace

int main() {
  using facile::world::Cooldowns;
  using facile::world::ItemStack;
  using facile::world::UseCooldown;
  using facile::world::component;
  using facile::world::group;

  const std::string pearl = "minecraft:ender_pearl";

  // Empty cooldowns have no entry to shade or report.
  Cooldowns c;
  if (!c.is_empty() || c.percent(pearl, 0.0f) != 0.0f || c.is_on_cooldown(pearl)) {
    std::cerr << "default cooldowns\n";
    return 1;
  }

  // addCooldown starts at 1.0 for 20 ticks.
  c.add(pearl, 20);
  if (c.percent(pearl, 0.0f) != 1.0f || !c.is_on_cooldown(pearl)) {
    std::cerr << "add\n";
    return 1;
  }

  // Ten ticks halve it; a partial tick moves within the current tick.
  for (int i = 0; i < 10; ++i) {
    if (!c.tick().empty()) { std::cerr << "early end\n"; return 1; }
  }
  if (!close(c.percent(pearl, 0.0f), 0.5f) || !close(c.percent(pearl, 0.5f), 0.475f)) {
    std::cerr << "half life / partial tick\n";
    return 1;
  }

  // The entry survives through tick 19.
  for (int i = 0; i < 9; ++i) c.tick();
  if (!c.is_on_cooldown(pearl) || !close(c.percent(pearl, 0.0f), 0.05f)) {
    std::cerr << "last tick\n";
    return 1;
  }

  // tick drops it at its end tick and returns the ended group once.
  if (c.tick() != std::vector<std::string>{pearl} || !c.is_empty() ||
      c.is_on_cooldown(pearl) || c.percent(pearl, 0.0f) != 0.0f) {
    std::cerr << "expiry\n";
    return 1;
  }

  // Seconds -> ticks truncates like Rust's `as i32` (saturating, NaN -> 0).
  if (UseCooldown{2.0f, std::nullopt}.ticks() != 40 ||
      UseCooldown{-0.5f, std::nullopt}.ticks() != 0 ||
      UseCooldown{std::numeric_limits<float>::quiet_NaN(), std::nullopt}.ticks() != 0 ||
      UseCooldown{1e30f, std::nullopt}.ticks() != std::numeric_limits<std::int32_t>::max()) {
    std::cerr << "ticks conversion\n";
    return 1;
  }

  // items.json form: seconds is required, cooldown_group optional.
  auto one = UseCooldown::from_json("{\"seconds\": 1.0}");
  auto grouped = UseCooldown::from_json("{\"seconds\": 2.5, \"cooldown_group\": \"minecraft:pearls\"}");
  if (!one || one->seconds != 1.0f || one->group || one->ticks() != 20 ||
      !grouped || !close(grouped->seconds, 2.5f) || !grouped->group ||
      *grouped->group != "minecraft:pearls" || grouped->ticks() != 50 ||
      UseCooldown::from_json("{\"cooldown_group\": \"x\"}")) {
    std::cerr << "from_json\n";
    return 1;
  }

  // NbtOps reads every numeric tag; seconds: 5 is 100 ticks.
  auto from = [](Tag seconds) {
    return UseCooldown::from_tag(compound({{"seconds", std::move(seconds)}}));
  };
  auto byte = from(Tag::byte(5));
  auto short_ = from(Tag::short_(5));
  auto int_ = from(Tag::int_(5));
  auto long_ = from(Tag::long_(5));
  auto float_ = from(Tag{Tag::Storage{5.0f}});
  auto double_ = from(Tag{Tag::Storage{2.5}});
  if (!byte || !short_ || !int_ || !long_ || !float_ || !double_ ||
      byte->seconds != 5.0f || short_->seconds != 5.0f || int_->seconds != 5.0f ||
      long_->seconds != 5.0f || float_->seconds != 5.0f || double_->seconds != 2.5f ||
      int_->ticks() != 100 || UseCooldown::from_tag(Tag::string("not a compound"))) {
    std::cerr << "from_tag numbers\n";
    return 1;
  }

  // A stack's own component wins over the item default, group included.
  UseCooldown default_component{1.0f, std::nullopt};
  ItemStack plain{pearl, 1, 0, std::nullopt};
  ItemStack patched{pearl, 1, 0,
                    compound({{"minecraft:use_cooldown",
                               compound({{"seconds", Tag{Tag::Storage{2.0f}}},
                                         {"cooldown_group", Tag::string("minecraft:pearls")}})}})};
  ItemStack dirt{"minecraft:dirt", 1, 0, std::nullopt};
  auto patched_component = component(patched, &default_component);
  if (group(plain, &default_component) != pearl ||
      !patched_component || patched_component->ticks() != 40 ||
      group(patched, &default_component) != "minecraft:pearls" ||
      component(dirt, nullptr)) {
    std::cerr << "component / group\n";
    return 1;
  }

  // removeCooldown drops one group and leaves the others counting.
  Cooldowns r;
  r.add("a", 5);
  r.add("b", 10);
  r.remove("a");
  for (int i = 0; i < 5; ++i) r.tick();
  const bool removed = r.percent("a", 0.0f) == 0.0f && close(r.percent("b", 0.0f), 0.5f);
  // Four more ticks leave `b` alive; the fifth returns its end event.
  for (int i = 0; i < 4; ++i) r.tick();
  if (!removed || r.tick() != std::vector<std::string>{"b"} || !r.is_empty()) {
    std::cerr << "remove\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
