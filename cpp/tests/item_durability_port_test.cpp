#include "facile/world/item_durability.hpp"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

namespace {

using facile::core::nbt::Tag;
using facile::world::DurabilityItems;
using facile::world::DurabilityStack;
using facile::world::StackDurabilityData;
using facile::world::mining_damage_capacity;
using facile::world::stack_max_damage;

bool check(bool condition, const char* what) {
  if (!condition) std::cerr << "failed: " << what << '\n';
  return condition;
}

DurabilityStack make_stack(std::string item, std::uint32_t count = 1) {
  return DurabilityStack{std::move(item), count, 0, std::nullopt};
}

}  // namespace

int main() {
  DurabilityItems items;
  items.insert("minecraft:stick", 0);
  items.insert("minecraft:diamond_pickaxe", 1561);
  bool ok = true;

  // Prototype durability, no stack components.
  ok &= check(stack_max_damage(items, make_stack("minecraft:diamond_pickaxe")) == 1561,
              "prototype max damage");

  // A normally non-durable stack becomes damageable with an explicit DAMAGE.
  DurabilityStack stick = make_stack("minecraft:stick");
  stick.extra = StackDurabilityData{};
  stick.extra->explicit_zero_damage = true;
  stick.extra->set_other("minecraft:max_damage", Tag::int_(20));
  ok &= check(stack_max_damage(items, stick) == 20 && mining_damage_capacity(items, stick) == 20,
              "stack-carried max damage");

  // Removing either component, or adding UNBREAKABLE, takes that away.
  DurabilityStack no_damage = stick;
  no_damage.extra->set_other("!minecraft:damage", Tag::compound());
  DurabilityStack no_max = stick;
  no_max.extra->set_other("!minecraft:max_damage", Tag::compound());
  DurabilityStack unbreakable = stick;
  unbreakable.extra->set_other("minecraft:unbreakable", Tag::compound());
  ok &= check(stack_max_damage(items, no_damage) == 0 && stack_max_damage(items, no_max) == 0 &&
                  stack_max_damage(items, unbreakable) == 0,
              "removed components and unbreakable");

  // MAX_DAMAGE alone does not supply DAMAGE.
  DurabilityStack only_max = make_stack("minecraft:stick");
  only_max.extra = StackDurabilityData{};
  only_max.extra->set_other("minecraft:max_damage", Tag::int_(20));
  ok &= check(stack_max_damage(items, only_max) == 0, "max damage without damage");

  // The stack's MAX_DAMAGE overrides a durable prototype's.
  DurabilityStack pickaxe = make_stack("minecraft:diamond_pickaxe");
  pickaxe.extra = StackDurabilityData{};
  pickaxe.extra->explicit_zero_damage = true;
  pickaxe.extra->set_other("minecraft:max_damage", Tag::int_(20));
  ok &= check(stack_max_damage(items, pickaxe) == 20, "prototype override");

  DurabilityStack air = stick;
  air.item = "minecraft:air";
  ok &= check(stack_max_damage(items, air) == 0, "air");

  DurabilityStack empty = stick;
  empty.count = 0;
  ok &= check(stack_max_damage(items, empty) == 0, "empty stack");

  // Nonzero DAMAGE supplies the component even without the explicit-zero flag.
  DurabilityStack worn = stick;
  worn.damage = 3;
  worn.extra->explicit_zero_damage = false;
  ok &= check(stack_max_damage(items, worn) == 20, "worn stack");

  // Rust's as_int: float/double truncate and saturate, long wraps, other tags read zero.
  DurabilityStack numeric = stick;
  numeric.extra->set_other("minecraft:max_damage", Tag{12.9});
  ok &= check(stack_max_damage(items, numeric) == 12, "double truncation");
  numeric.extra->set_other("minecraft:max_damage", Tag::long_((std::int64_t{1} << 32) + 5));
  const bool wrapped = stack_max_damage(items, numeric) == 5;
  numeric.extra->set_other("minecraft:max_damage", Tag::int_(-3));
  const bool clamped = stack_max_damage(items, numeric) == 0;
  numeric.extra->set_other("minecraft:max_damage", Tag::string("20"));
  ok &= check(wrapped && clamped && stack_max_damage(items, numeric) == 0,
              "numeric max damage conversions");

  if (!ok) return 1;
  std::cout << "ok\n";
  return 0;
}
