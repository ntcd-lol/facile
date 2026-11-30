#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <unordered_set>
#include <vector>

#include "facile/core/position.hpp"

namespace facile::core {

struct TickTypeId {
  std::uint32_t value = 0;
  friend constexpr bool operator==(const TickTypeId&, const TickTypeId&) = default;
};

struct SavedTick;

enum class TickPriority : std::int8_t {
  ExtremelyHigh = -3,
  VeryHigh = -2,
  High = -1,
  Normal = 0,
  Low = 1,
  VeryLow = 2,
  ExtremelyLow = 3,
};

[[nodiscard]] constexpr TickPriority tick_priority_by_value(std::int32_t value) {
  if (value <= -3) return TickPriority::ExtremelyHigh;
  switch (value) {
  case -2: return TickPriority::VeryHigh;
  case -1: return TickPriority::High;
  case 1: return TickPriority::Low;
  case 2: return TickPriority::VeryLow;
  default: return value >= 3 ? TickPriority::ExtremelyLow : TickPriority::Normal;
  }
}

struct ScheduledTick {
  TickTypeId kind{};
  BlockPos pos{};
  std::int64_t trigger_tick = 0;
  TickPriority priority = TickPriority::Normal;
  std::int64_t sub_tick_order = 0;

  [[nodiscard]] int drain_cmp(const ScheduledTick& o) const {
    if (trigger_tick != o.trigger_tick) return trigger_tick < o.trigger_tick ? -1 : 1;
    return intra_cmp(o);
  }
  [[nodiscard]] int intra_cmp(const ScheduledTick& o) const {
    const auto p = static_cast<int>(priority), op = static_cast<int>(o.priority);
    if (p != op) return p < op ? -1 : 1;
    if (sub_tick_order != o.sub_tick_order) return sub_tick_order < o.sub_tick_order ? -1 : 1;
    return 0;
  }
  [[nodiscard]] SavedTick saved(std::int64_t game_time) const; // defined after SavedTick
};

struct SavedTick {
  TickTypeId kind{};
  BlockPos pos{};
  std::int32_t delay = 0;
  TickPriority priority = TickPriority::Normal;

  [[nodiscard]] ScheduledTick unpack(std::int64_t game_time, std::int64_t sub_tick_order) const {
    return ScheduledTick{kind, pos, game_time + static_cast<std::int64_t>(delay), priority, sub_tick_order};
  }
};

inline SavedTick ScheduledTick::saved(std::int64_t game_time) const {
  return SavedTick{kind, pos, static_cast<std::int32_t>(trigger_tick - game_time), priority};
}

[[nodiscard]] inline SavedTick saved_tick(ScheduledTick t, std::int64_t game_time) { return t.saved(game_time); }

// JDK PriorityQueue-style array heap with comparator.
template <class T, class Cmp>
class TickHeap {
public:
  TickHeap() = default;
  explicit TickHeap(Cmp compare) : compare_(compare) {}

  [[nodiscard]] std::optional<T> peek() const { return values_.empty() ? std::nullopt : std::optional<T>(values_[0]); }
  void push(T value) { values_.push_back(value); up(values_.size() - 1, value); }
  void push(T value, Cmp) { push(value); }
  [[nodiscard]] std::optional<T> pop() {
    if (values_.empty()) return std::nullopt;
    T first = values_[0]; T last = values_.back(); values_.pop_back();
    if (!values_.empty()) down(0, last);
    return first;
  }
  [[nodiscard]] std::optional<T> pop(Cmp) { return pop(); }
  [[nodiscard]] const std::vector<T>& values() const { return values_; }
  [[nodiscard]] std::size_t size() const { return values_.size(); }

private:
  void up(std::size_t index, T value) {
    while (index > 0) { const std::size_t parent = (index - 1) / 2; if (compare_(value, values_[parent]) >= 0) break; values_[index] = values_[parent]; index = parent; }
    values_[index] = value;
  }
  void down(std::size_t index, T value) {
    const std::size_t half = values_.size() / 2;
    while (index < half) { std::size_t child = index * 2 + 1; const std::size_t right = child + 1; if (right < values_.size() && compare_(values_[child], values_[right]) > 0) child = right; if (compare_(value, values_[child]) <= 0) break; values_[index] = values_[child]; index = child; }
    values_[index] = value;
  }
  Cmp compare_;
  std::vector<T> values_;
};

struct TickKeyHash {
  std::size_t operator()(const std::pair<TickTypeId, BlockPos>& p) const noexcept {
    return std::hash<std::uint32_t>{}(p.first.value) ^ (std::hash<BlockPos>{}(p.second) << 1);
  }
};
struct TickKeyEq {
  bool operator()(const std::pair<TickTypeId, BlockPos>& a, const std::pair<TickTypeId, BlockPos>& b) const noexcept {
    return a.first == b.first && a.second == b.second;
  }
};

// Per-chunk scheduled ticks, ported from horizon-core ticks::ChunkTicks (core subset).
class ChunkTicks {
public:
  static ChunkTicks from_saved(std::vector<SavedTick> ticks) {
    ChunkTicks c;
    c.pending_ = ticks;
    // Simplified: schedule immediately with sub_tick_order assigned by caller later; keep count.
    // Rust keeps pending until unpack; here we expose pending + count.
    c.pending_count_ = ticks.size();
    return c;
  }

  [[nodiscard]] std::optional<ScheduledTick> peek() const { return heap_.peek(); }
  [[nodiscard]] std::optional<ScheduledTick> poll() {
    auto tick = heap_.pop([](const ScheduledTick& a, const ScheduledTick& b) { return a.drain_cmp(b); });
    if (tick) positions_.erase(key(*tick));
    return tick;
  }
  // First schedule wins for type/position.
  bool schedule(const ScheduledTick& tick) {
    if (!positions_.insert(key(tick)).second) return false;
    heap_.push(tick, [](const ScheduledTick& a, const ScheduledTick& b) { return a.drain_cmp(b); });
    return true;
  }
  [[nodiscard]] bool has_scheduled(BlockPos pos, TickTypeId kind) const { return positions_.contains(std::pair{kind, pos}); }
  [[nodiscard]] std::size_t count() const { return heap_.size() + pending_count_; }
  [[nodiscard]] const std::vector<ScheduledTick>& queued() const { return heap_.values(); }
  [[nodiscard]] const std::vector<SavedTick>& pending() const { return pending_; }

  template <class Pred>
  void remove_if(Pred predicate) {
    // Simplified stable filter preserving heap order; rebuild.
    std::vector<ScheduledTick> kept;
    auto cmp = [](const ScheduledTick& a, const ScheduledTick& b) { return a.drain_cmp(b); };
    // rebuild heap with kept
    std::vector<ScheduledTick> current = heap_.values();
    // This is not full JDK removal parity; safe rebuild.
    // (Full remove_if ordering parity is TODO.)
    positions_.clear();
    TickHeap<ScheduledTick, int (*)(const ScheduledTick&, const ScheduledTick&)> next{cmp};
    for (const auto& t : current) {
      if (predicate(t)) continue;
      next.push(t); positions_.insert(key(t));
    }
    heap_ = next;
  }

private:
  [[nodiscard]] static std::pair<TickTypeId, BlockPos> key(const ScheduledTick& t) { return {t.kind, t.pos}; }
  TickHeap<ScheduledTick, int (*)(const ScheduledTick&, const ScheduledTick&)> heap_{
      [](const ScheduledTick& a, const ScheduledTick& b) { return a.drain_cmp(b); }};
  std::unordered_set<std::pair<TickTypeId, BlockPos>, TickKeyHash, TickKeyEq> positions_;
  std::vector<SavedTick> pending_;
  std::size_t pending_count_ = 0;
};

} // namespace facile::core
