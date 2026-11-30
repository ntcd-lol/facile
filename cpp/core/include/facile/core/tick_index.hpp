#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace facile::core {

// Deadline index from horizon-core ticks::index: a fastutil-style open-addressed
// i64 -> i64 map. Zero is the empty-key sentinel, so key 0 lives in the extra
// slot at index capacity(); traversal runs from that slot downwards.
class DeadlineIndex {
public:
  DeadlineIndex() : keys_(33, 0), values_(33, 0) {}

  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::size_t capacity() const noexcept { return keys_.size() - 1; }
  [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

  // Rust: (key as u64).wrapping_mul(GOLDEN) ^= >> 32; ^= >> 16.
  [[nodiscard]] static std::uint64_t mix(std::int64_t key) noexcept {
    std::uint64_t value = static_cast<std::uint64_t>(key) * 0x9e3779b97f4a7c15ULL;
    value ^= value >> 32;
    value ^= value >> 16;
    return value;
  }

  [[nodiscard]] std::size_t find(std::int64_t key) const noexcept {
    if (key == 0) return capacity();
    const std::size_t mask = capacity() - 1;
    std::size_t slot = static_cast<std::size_t>(mix(key)) & mask;
    while (keys_[slot] != 0 && keys_[slot] != key) slot = (slot + 1) & mask;
    return slot;
  }

  void put(std::int64_t key, std::int64_t value) {
    const std::size_t slot = find(key);
    const bool exists = key == 0 ? zero_ : keys_[slot] != 0;
    values_[slot] = value;
    if (exists) return;
    keys_[slot] = key;
    if (key == 0) zero_ = true;
    const std::size_t old_size = size_;
    ++size_;
    if (old_size >= capacity() * 3 / 4) rehash(capacity() * 2);
  }

  // Reinsertion runs back to front: that fixes ties between displaced keys and
  // therefore the exact iterator order after save loading.
  void rehash(std::size_t capacity) {
    std::vector<std::int64_t> old_keys = std::move(keys_);
    std::vector<std::int64_t> old_values = std::move(values_);
    keys_.assign(capacity + 1, 0);
    values_.assign(capacity + 1, 0);
    for (std::size_t slot = old_keys.size() - 1; slot > 0;) {
      --slot;
      if (old_keys[slot] == 0) continue;
      const std::size_t destination = find(old_keys[slot]);
      keys_[destination] = old_keys[slot];
      values_[destination] = old_values[slot];
    }
    values_[capacity] = old_values.back();
  }

  // Deletion via backward shift. Keys that wrap past the end are reported in
  // wrapped so visit() can find them again; remove() intentionally discards them.
  void shift_keys(std::size_t hole, std::vector<std::int64_t>& wrapped) {
    const std::size_t mask = capacity() - 1;
    for (;;) {
      std::size_t slot = (hole + 1) & mask;
      for (;;) {
        const std::int64_t key = keys_[slot];
        if (key == 0) {
          keys_[hole] = 0;
          return;
        }
        const std::size_t home = static_cast<std::size_t>(mix(key)) & mask;
        const bool crosses = hole <= slot ? (hole >= home || home > slot) : (hole >= home && home > slot);
        if (crosses) break;
        slot = (slot + 1) & mask;
      }
      if (slot < hole) wrapped.push_back(keys_[slot]);
      keys_[hole] = keys_[slot];
      values_[hole] = values_[slot];
      hole = slot;
    }
  }

  void remove(std::int64_t key) {
    const std::size_t slot = find(key);
    if (key == 0) {
      if (!zero_) return;
      zero_ = false;
    } else {
      if (keys_[slot] == 0) return;
      std::vector<std::int64_t> wrapped;
      shift_keys(slot, wrapped);
    }
    --size_;
    if (capacity() > 32 && size_ < capacity() * 3 / 16) rehash(capacity() / 2);
  }

  // Vanilla iterator order: key 0 first, then occupied slots downwards. The
  // callback may update the deadline; returning true removes the entry.
  template <class Action>
  void visit(Action&& action) {
    std::size_t remaining = size_;
    std::int64_t position = static_cast<std::int64_t>(capacity());
    std::vector<std::int64_t> wrapped;
    bool zero = zero_;
    std::size_t slot = 0;
    while (remaining > 0) {
      --remaining;
      if (zero) {
        zero = false;
        slot = capacity();
      } else {
        for (;;) {
          --position;
          if (position < 0) {
            slot = find(wrapped.at(static_cast<std::size_t>(-position - 1)));
            break;
          }
          if (keys_[static_cast<std::size_t>(position)] != 0) {
            slot = static_cast<std::size_t>(position);
            break;
          }
        }
      }
      const std::int64_t key = keys_[slot];
      if (!action(key, values_[slot])) continue;
      if (slot == capacity()) {
        zero_ = false;
        --size_;
      } else if (position >= 0) {
        // Iterator removal does not shrink the table.
        shift_keys(slot, wrapped);
        --size_;
      } else {
        remove(key);
      }
    }
  }

  [[nodiscard]] bool contains(std::int64_t key) const noexcept {
    if (key == 0) return zero_;
    return keys_[find(key)] == key;
  }

  [[nodiscard]] std::optional<std::int64_t> get(std::int64_t key) const noexcept {
    if (key == 0) return zero_ ? std::optional<std::int64_t>(values_[capacity()]) : std::nullopt;
    const std::size_t slot = find(key);
    return keys_[slot] == key ? std::optional<std::int64_t>(values_[slot]) : std::nullopt;
  }

private:
  std::vector<std::int64_t> keys_;
  std::vector<std::int64_t> values_;
  bool zero_ = false;
  std::size_t size_ = 0;
};

} // namespace facile::core
