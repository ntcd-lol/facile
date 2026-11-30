#include "facile/world/item_stack_storage.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace {

bool check(bool ok, const char* label) {
  if (!ok) std::cerr << "failed: " << label << '\n';
  return ok;
}

struct ConsumeError {
  int code;
};

} // namespace

int main() {
  using facile::world::ItemStackData;
  using facile::world::Prototype;
  using facile::world::Result;

  const Prototype<int, int> proto{{1, 10}, {2, 20}};

  ItemStackData<int, int, int> stack(7, 0, 3, proto);
  if (!check(!stack.is_empty() && stack.stored_item() == 7 && stack.item() == 7 && stack.count() == 3 &&
                 stack.pop_time == 0 && stack.components.get(1) == 10 && stack.components.get(2) == 20,
             "non-empty accessors")) {
    return 1;
  }

  ItemStackData<int, int, int> air_stack(0, 0, 5, proto);
  ItemStackData<int, int, int> zero_stack(7, 0, 0, proto);
  if (!check(air_stack.is_empty() && air_stack.item() == 0 && air_stack.count() == 0 && air_stack.stored_item() == 0 &&
                 zero_stack.is_empty() && zero_stack.item() == 0 && zero_stack.count() == 0 && zero_stack.stored_item() == 7 &&
                 !zero_stack.component(1).has_value() && zero_stack.visible_patch().entries().empty(),
             "empty by air and by count")) {
    return 1;
  }

  ItemStackData<int, int, int> limited(7, 0, 10, proto);
  limited.limit_size(4);
  const bool clamped = limited.count() == 4;
  limited.limit_size(8);
  const bool held = limited.count() == 4;
  limited.limit_size(-2);
  if (!check(clamped && held && limited.is_empty() && limited.count() == 0 && limited.raw_count() == -2, "limit_size")) {
    return 1;
  }

  ItemStackData<int, int, int> patched(7, 0, 3, proto);
  auto set_result = patched.components.set(1, std::optional<int>(11));
  const bool previous_base = set_result.ok() && set_result.value() == std::optional<int>(10);
  const bool removed = patched.components.remove(2) == std::optional<int>(20);
  const auto patch_entries = patched.visible_patch().entries();
  const bool visible_patch_ok = patch_entries.size() == 2 && patch_entries[0].first == 1 &&
                                patch_entries[0].second == std::optional<int>(11) && patch_entries[1].first == 2 &&
                                !patch_entries[1].second.has_value();
  if (!check(previous_base && removed && patched.component(1) == 11 && !patched.component(2).has_value() &&
                 visible_patch_ok && patched.components.len() == 1 && patched.components.keys() == std::vector<int>{1},
             "component patch")) {
    return 1;
  }

  ItemStackData<int, int, int> math(7, 0, 3, proto);
  math.grow(4);
  math.shrink(2);
  math.grow(-10);
  const bool emptied = math.is_empty() && math.count() == 0 && math.raw_count() == -5;
  math.grow(2);
  ItemStackData<int, int, int> wrapped(7, 0, 3, proto);
  wrapped.grow(std::numeric_limits<std::int32_t>::max());
  ItemStackData<int, int, int> negated(7, 0, 1, proto);
  negated.shrink(std::numeric_limits<std::int32_t>::min());
  if (!check(emptied && math.count() == 2 && math.raw_count() == 2 && wrapped.raw_count() == -2147483646 &&
                 negated.raw_count() == -2147483647,
             "grow, shrink and wrapping")) {
    return 1;
  }

  ItemStackData<int, int, int> original(7, 0, 5, proto);
  (void)original.components.set(1, std::optional<int>(11));
  auto copied = original.copy_with_count(9);
  const bool copy_ok = copied.is_stack() && copied.value().count() == 9 && copied.value().item() == 7 &&
                       copied.value().component(1) == 11 && original.count() == 5;
  auto cleared = original.copy_and_clear();
  if (!check(copy_ok && cleared.is_stack() && cleared.value().count() == 5 && cleared.value().component(1) == 11 &&
                 original.is_empty() && original.raw_count() == 0 && original.stored_item() == 7 && original.copy().is_empty(),
             "copy family")) {
    return 1;
  }

  ItemStackData<int, int, int> split_stack(7, 0, 9, proto);
  auto part = split_stack.split(4);
  bool split_ok = part.is_stack() && part.value().count() == 4 && split_stack.count() == 5;
  auto rest = split_stack.split(20);
  split_ok = split_ok && rest.is_stack() && rest.value().count() == 5 && split_stack.is_empty() && split_stack.raw_count() == 0;
  ItemStackData<int, int, int> empty_split(7, 0, 0, proto);
  auto odd = empty_split.split(-3);
  if (!check(split_ok && odd.is_empty() && empty_split.count() == 3 && empty_split.stored_item() == 7, "split")) {
    return 1;
  }

  const Prototype<int, int> proto2{{1, 99}, {3, 30}};
  ItemStackData<int, int, int> source(7, 0, 6, proto);
  (void)source.components.set(1, std::optional<int>(11));
  auto transmuted = source.transmute_copy(42, proto2, 2);
  const bool transmute_ok =
      transmuted.is_stack() && transmuted.value().item() == 42 && transmuted.value().stored_item() == 42 &&
      transmuted.value().count() == 2 && transmuted.value().pop_time == 0 && transmuted.value().component(1) == 11 &&
      transmuted.value().component(3) == 30 && source.item() == 7;
  ItemStackData<int, int, int> empty_source(0, 0, 5, proto);
  if (!check(transmute_ok && empty_source.transmute_copy(42, proto2, 2).is_empty(), "transmute_copy")) {
    return 1;
  }

  ItemStackData<int, int, int> a(7, 0, 5, proto);
  ItemStackData<int, int, int> b(7, 0, 5, proto);
  bool compare_ok = a.same_item(b) && a.same_item_components(b) && a.matches(b);
  (void)a.components.set(1, std::optional<int>(11));
  compare_ok = compare_ok && a.same_item(b) && !a.same_item_components(b) && !a.matches(b);
  (void)b.components.set(1, std::optional<int>(11));
  compare_ok = compare_ok && a.matches(b);
  ItemStackData<int, int, int> other(8, 0, 5, proto);
  ItemStackData<int, int, int> empty_a(7, 0, 0, proto);
  ItemStackData<int, int, int> empty_b(8, 0, 0, proto);
  if (!check(compare_ok && !a.same_item(other) && empty_a.same_item(empty_b) && empty_a.matches(empty_b),
             "comparisons")) {
    return 1;
  }

  ItemStackData<int, int, int> c1(7, 0, 10, proto);
  auto r1 = c1.consume(3, false, [](ItemStackData<int, int, int>&) { return true; });
  ItemStackData<int, int, int> c2(7, 0, 10, proto);
  auto r2 = c2.consume(3, true, [](ItemStackData<int, int, int>&) { return true; });
  ItemStackData<int, int, int> c3(7, 0, 10, proto);
  auto r3 = c3.consume(3, true, [](ItemStackData<int, int, int>&) { return false; });
  ItemStackData<int, int, int> c4(7, 0, 10, proto);
  auto r4 = c4.consume_and_return(4, false, [](ItemStackData<int, int, int>&) { return false; });
  ItemStackData<int, int, int> c5(7, 0, 10, proto);
  auto r5 = c5.consume(3, true, [](ItemStackData<int, int, int>&) -> Result<bool, ConsumeError> {
    return ConsumeError{9};
  });
  const bool consume_ok = r1.ok() && c1.count() == 7 && r2.ok() && c2.count() == 10 && r3.ok() && c3.count() == 7 &&
                          r4.ok() && r4.value().is_stack() && r4.value().value().count() == 4 && c4.count() == 6 &&
                          !r5.ok() && r5.error().code == 9 && c5.count() == 10;
  if (!check(consume_ok, "consume and consume_and_return")) {
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
