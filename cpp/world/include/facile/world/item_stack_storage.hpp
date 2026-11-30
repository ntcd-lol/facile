#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace facile::world {

struct MissingPrototype {};

template <class T, class E>
class Result {
public:
  Result(T value) : ok_(true), value_(std::move(value)) {}
  Result(E error) : ok_(false), error_(std::move(error)) {}

  [[nodiscard]] bool ok() const noexcept { return ok_; }
  [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

  T& value() {
    if (!ok_) throw std::logic_error("Result has no value");
    return *value_;
  }
  const T& value() const {
    if (!ok_) throw std::logic_error("Result has no value");
    return *value_;
  }
  E& error() {
    if (ok_) throw std::logic_error("Result has no error");
    return *error_;
  }
  const E& error() const {
    if (ok_) throw std::logic_error("Result has no error");
    return *error_;
  }

private:
  bool ok_;
  std::optional<T> value_;
  std::optional<E> error_;
};

template <class E>
class Result<void, E> {
public:
  Result() = default;
  Result(E error) : ok_(false), error_(std::move(error)) {}

  [[nodiscard]] bool ok() const noexcept { return ok_; }
  [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

  void value() const {
    if (!ok_) throw std::logic_error("Result has no value");
  }
  E& error() {
    if (ok_) throw std::logic_error("Result has no error");
    return *error_;
  }
  const E& error() const {
    if (ok_) throw std::logic_error("Result has no error");
    return *error_;
  }

private:
  bool ok_ = true;
  std::optional<E> error_;
};

namespace detail {

struct NoConsumeError {};

inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) noexcept {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

inline std::int32_t wrapping_neg_i32(std::int32_t a) noexcept {
  return std::bit_cast<std::int32_t>(0u - static_cast<std::uint32_t>(a));
}

template <class Entries>
[[nodiscard]] bool entries_equal(const Entries& a, const Entries& b) {
  if (a.size() != b.size()) return false;
  for (const auto& entry : a) {
    bool found = false;
    for (const auto& other : b) {
      if (entry.first == other.first) {
        if (!(entry.second == other.second)) return false;
        found = true;
        break;
      }
    }
    if (!found) return false;
  }
  return true;
}

template <class R>
struct ConsumeTraits;

template <>
struct ConsumeTraits<bool> {
  using error_type = NoConsumeError;
  static bool ok(bool) noexcept { return true; }
  static bool value(bool r) noexcept { return r; }
  static error_type error(bool) noexcept { return {}; }
};

template <class E>
struct ConsumeTraits<Result<bool, E>> {
  using error_type = E;
  static bool ok(const Result<bool, E>& r) noexcept { return r.ok(); }
  static bool value(const Result<bool, E>& r) { return r.value(); }
  static E error(Result<bool, E>& r) { return std::move(r.error()); }
};

} // namespace detail

// Self-contained port of component_patch.rs: shared prototype plus ordered,
// copy-on-write patch. Callers supply key order and matching equality.
template <class K, class V>
class Prototype {
public:
  using Entry = std::pair<K, V>;

  Prototype() = default;
  explicit Prototype(std::vector<Entry> entries) : entries_(deduplicate(std::move(entries))) {}
  Prototype(std::initializer_list<Entry> entries) : Prototype(std::vector<Entry>(entries)) {}

  [[nodiscard]] std::optional<V> get(const K& key) const {
    for (const auto& [k, v] : entries_) {
      if (k == key) return v;
    }
    return std::nullopt;
  }
  [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }

  friend bool operator==(const Prototype& a, const Prototype& b) { return detail::entries_equal(a.entries_, b.entries_); }

private:
  static std::vector<Entry> deduplicate(std::vector<Entry> entries) {
    std::vector<Entry> result;
    for (auto& entry : entries) {
      bool replaced = false;
      for (auto& existing : result) {
        if (existing.first == entry.first) {
          existing.second = std::move(entry.second);
          replaced = true;
          break;
        }
      }
      if (!replaced) result.push_back(std::move(entry));
    }
    return result;
  }

  std::vector<Entry> entries_;
};

template <class K, class V>
class Patch {
public:
  // nullopt is an explicit removal, distinct from a missing patch entry.
  using Entry = std::pair<K, std::optional<V>>;

  Patch() = default;
  explicit Patch(std::vector<Entry> entries) : entries_(deduplicate(std::move(entries))) {}
  Patch(std::initializer_list<Entry> entries) : Patch(std::vector<Entry>(entries)) {}

  [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }
  std::vector<Entry>& entries() noexcept { return entries_; }

  friend bool operator==(const Patch& a, const Patch& b) { return detail::entries_equal(a.entries_, b.entries_); }

private:
  static std::vector<Entry> deduplicate(std::vector<Entry> entries) {
    std::vector<Entry> result;
    for (auto& entry : entries) {
      bool replaced = false;
      for (auto& existing : result) {
        if (existing.first == entry.first) {
          existing.second = std::move(entry.second);
          replaced = true;
          break;
        }
      }
      if (!replaced) result.push_back(std::move(entry));
    }
    return result;
  }

  std::vector<Entry> entries_;
};

template <class K, class V>
class ComponentMap {
public:
  using PrototypeType = Prototype<K, V>;
  using PatchType = Patch<K, V>;
  using Entry = std::pair<K, V>;

  ComponentMap() = default;
  explicit ComponentMap(PrototypeType prototype) : prototype_(std::move(prototype)) {}

  static ComponentMap from_patch(PrototypeType prototype, const PatchType& patch) {
    bool sanitized = true;
    for (const auto& [key, value] : patch.entries()) {
      const std::optional<V> base = prototype.get(key);
      if (value) {
        if (value == base) {
          sanitized = false;
          break;
        }
      } else if (base.has_value()) {
        sanitized = false;
        break;
      }
    }
    if (sanitized) return ComponentMap(std::move(prototype), patch);
    ComponentMap result(std::move(prototype));
    result.apply_patch(patch);
    return result;
  }

  [[nodiscard]] const PrototypeType& prototype() const noexcept { return prototype_; }
  [[nodiscard]] std::optional<V> get(const K& key) const {
    for (const auto& [k, v] : patch_.entries()) {
      if (k == key) return v;
    }
    return prototype_.get(key);
  }
  [[nodiscard]] bool has_non_default(const K& key) const {
    for (const auto& [k, v] : patch_.entries()) {
      if (k == key) return true;
    }
    return false;
  }

  // A removal covering a prototype value returns that base value; removing a
  // key with no prototype reports MissingPrototype after the mutation.
  [[nodiscard]] Result<std::optional<V>, MissingPrototype> set(K key, std::optional<V> value) {
    const std::optional<V> base = prototype_.get(key);
    std::optional<std::optional<V>> previous;
    if (value == base) {
      previous = remove_patch_entry(key);
    } else {
      previous = put_patch_entry(std::move(key), std::move(value));
    }
    if (previous.has_value()) {
      if (previous->has_value()) return Result<std::optional<V>, MissingPrototype>(std::move(*previous));
      if (base.has_value()) return Result<std::optional<V>, MissingPrototype>(std::optional<V>(base));
      return Result<std::optional<V>, MissingPrototype>(MissingPrototype{});
    }
    return Result<std::optional<V>, MissingPrototype>(base);
  }

  [[nodiscard]] std::optional<V> remove(const K& key) {
    const std::optional<V> base = prototype_.get(key);
    std::optional<std::optional<V>> previous;
    if (base.has_value()) {
      previous = put_patch_entry(key, std::nullopt);
    } else {
      previous = remove_patch_entry(key);
    }
    if (previous.has_value()) return std::move(*previous);
    return base;
  }

  void apply_patch(const PatchType& patch) {
    for (const auto& [key, value] : patch.entries()) {
      if (value == prototype_.get(key)) {
        remove_patch_entry(key);
      } else {
        put_patch_entry(key, value);
      }
    }
  }
  void restore_patch(const PatchType& patch) { patch_ = patch; }
  void clear_patch() { patch_ = PatchType{}; }
  [[nodiscard]] PatchType as_patch() const { return PatchType(patch_.entries()); }

  // Patched values precede untouched prototype values; removed keys vanish.
  [[nodiscard]] std::vector<Entry> entries() const {
    std::vector<Entry> result;
    for (const auto& [key, value] : patch_.entries()) {
      if (value.has_value()) result.emplace_back(key, *value);
    }
    for (const auto& [key, value] : prototype_.entries()) {
      if (!has_non_default(key)) result.emplace_back(key, value);
    }
    return result;
  }
  [[nodiscard]] std::size_t len() const { return entries().size(); }
  [[nodiscard]] bool is_empty() const { return len() == 0; }

  // Key-set order starts with prototype keys, then applies the patch.
  [[nodiscard]] std::vector<K> keys() const {
    std::vector<K> result;
    for (const auto& [key, value] : prototype_.entries()) {
      result.push_back(key);
      (void)value;
    }
    for (const auto& [key, value] : patch_.entries()) {
      const auto it = std::find(result.begin(), result.end(), key);
      if (value.has_value()) {
        if (it == result.end()) result.push_back(key);
      } else if (it != result.end()) {
        result.erase(it);
      }
    }
    return result;
  }

  friend bool operator==(const ComponentMap& a, const ComponentMap& b) {
    return detail::entries_equal(a.prototype_.entries(), b.prototype_.entries()) &&
           detail::entries_equal(a.patch_.entries(), b.patch_.entries());
  }

private:
  ComponentMap(PrototypeType prototype, PatchType patch) : prototype_(std::move(prototype)), patch_(std::move(patch)) {}

  [[nodiscard]] std::optional<std::optional<V>> remove_patch_entry(const K& key) {
    for (auto it = patch_entries().begin(); it != patch_entries().end(); ++it) {
      if (it->first == key) {
        std::optional<std::optional<V>> previous(std::move(it->second));
        patch_entries().erase(it);
        return previous;
      }
    }
    return std::nullopt;
  }

  std::optional<std::optional<V>> put_patch_entry(K key, std::optional<V> value) {
    for (auto& [k, v] : patch_entries()) {
      if (k == key) {
        std::optional<std::optional<V>> previous(std::move(v));
        v = std::move(value);
        return previous;
      }
    }
    patch_entries().emplace_back(std::move(key), std::move(value));
    return std::nullopt;
  }

  std::vector<typename PatchType::Entry>& patch_entries() { return patch_.entries(); }

  PrototypeType prototype_;
  PatchType patch_;
};

template <class T>
class CopyResult {
public:
  CopyResult() = default;
  static CopyResult empty() { return CopyResult{}; }
  static CopyResult stack(T value) { return CopyResult{std::move(value)}; }

  [[nodiscard]] bool is_empty() const noexcept { return !stack_.has_value(); }
  [[nodiscard]] bool is_stack() const noexcept { return stack_.has_value(); }
  T& value() {
    if (!stack_) throw std::logic_error("CopyResult is Empty");
    return *stack_;
  }
  const T& value() const {
    if (!stack_) throw std::logic_error("CopyResult is Empty");
    return *stack_;
  }

private:
  explicit CopyResult(std::optional<T> stack) : stack_(std::move(stack)) {}
  std::optional<T> stack_;
};

// Port of horizon-world::item_stack_storage.rs. Stable object identity belongs
// to the containing item store; CopyResult::empty() is its canonical EMPTY.
template <class I, class K, class V>
class ItemStackData {
public:
  using Self = ItemStackData;
  using Map = ComponentMap<K, V>;

  ItemStackData(I item, I air, std::int32_t count, Prototype<K, V> prototype)
      : components(std::move(prototype)), item_(std::move(item)), air_(std::move(air)), count_(count) {}

  [[nodiscard]] bool is_empty() const { return item_ == air_ || count_ <= 0; }
  [[nodiscard]] I stored_item() const { return item_; }
  [[nodiscard]] I item() const { return is_empty() ? air_ : item_; }

  // Rust has a public count field and a count() method; C++ cannot. The method
  // stays faithful, raw access moves to raw_count().
  [[nodiscard]] std::int32_t count() const { return is_empty() ? 0 : count_; }
  [[nodiscard]] std::int32_t raw_count() const noexcept { return count_; }
  std::int32_t& raw_count() noexcept { return count_; }

  std::int32_t pop_time = 0;
  Map components;

  [[nodiscard]] std::optional<V> component(const K& key) const {
    if (is_empty()) return std::nullopt;
    return components.get(key);
  }
  [[nodiscard]] Patch<K, V> visible_patch() const {
    if (is_empty()) return Patch<K, V>{};
    return components.as_patch();
  }

  [[nodiscard]] CopyResult<Self> copy() const {
    if (is_empty()) return CopyResult<Self>::empty();
    return CopyResult<Self>::stack(*this);
  }
  [[nodiscard]] CopyResult<Self> copy_with_count(std::int32_t count) const {
    auto result = copy();
    if (result.is_stack()) result.value().count_ = count;
    return result;
  }
  [[nodiscard]] CopyResult<Self> copy_and_clear() {
    if (is_empty()) return CopyResult<Self>::empty();
    auto result = copy();
    count_ = 0;
    return result;
  }

  void grow(std::int32_t amount) { count_ = detail::wrapping_add_i32(count(), amount); }
  void shrink(std::int32_t amount) { grow(detail::wrapping_neg_i32(amount)); }
  void limit_size(std::int32_t limit) {
    if (!is_empty() && count() > limit) count_ = limit;
  }
  [[nodiscard]] CopyResult<Self> split(std::int32_t amount) {
    const std::int32_t taken = std::min(amount, count());
    auto result = copy_with_count(taken);
    shrink(taken);
    return result;
  }

  [[nodiscard]] CopyResult<Self> transmute_copy(I item, Prototype<K, V> prototype, std::int32_t count) const {
    if (is_empty()) return CopyResult<Self>::empty();
    auto map = Map::from_patch(std::move(prototype), components.as_patch());
    return CopyResult<Self>::stack(Self(std::move(item), air_, count, std::move(map)));
  }

  [[nodiscard]] bool same_item(const Self& other) const { return item() == other.item(); }
  [[nodiscard]] bool same_item_components(const Self& other) const {
    return same_item(other) && ((is_empty() && other.is_empty()) || components == other.components);
  }
  [[nodiscard]] bool matches(const Self& other) const { return count() == other.count() && same_item_components(other); }

  template <class F>
  auto consume(std::int32_t amount, bool has_actor, F&& infinite)
      -> Result<void, typename detail::ConsumeTraits<std::decay_t<std::invoke_result_t<F&, Self&>>>::error_type> {
    using R = std::decay_t<std::invoke_result_t<F&, Self&>>;
    using Traits = detail::ConsumeTraits<R>;
    using E = typename Traits::error_type;
    if (has_actor) {
      R result = std::invoke(std::forward<F>(infinite), *this);
      if (!Traits::ok(result)) return Result<void, E>(Traits::error(result));
      if (Traits::value(result)) return Result<void, E>{};
    }
    shrink(amount);
    return Result<void, E>{};
  }

  template <class F>
  auto consume_and_return(std::int32_t amount, bool has_actor, F&& infinite)
      -> Result<CopyResult<Self>, typename detail::ConsumeTraits<std::decay_t<std::invoke_result_t<F&, Self&>>>::error_type> {
    using R = std::decay_t<std::invoke_result_t<F&, Self&>>;
    using E = typename detail::ConsumeTraits<R>::error_type;
    auto result = copy_with_count(amount);
    auto consumed = consume(amount, has_actor, std::forward<F>(infinite));
    if (!consumed.ok()) return Result<CopyResult<Self>, E>(consumed.error());
    return Result<CopyResult<Self>, E>(std::move(result));
  }

private:
  ItemStackData(I item, I air, std::int32_t count, Map components)
      : components(std::move(components)), item_(std::move(item)), air_(std::move(air)), count_(count) {}

  I item_;
  I air_;
  std::int32_t count_;
};

} // namespace facile::world
