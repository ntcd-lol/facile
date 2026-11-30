#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/position.hpp"
#include "facile/core/ticks.hpp"

namespace facile::core {

// C++20 stand-in for Rust's Result<T, E> used by the generation routing API.
template <class T, class E>
class TickResult {
 public:
  using value_type = T;
  using error_type = E;

  static TickResult ok(T value) {
    return TickResult(std::variant<T, E>(std::in_place_index<0>, std::move(value)));
  }
  static TickResult err(E error) {
    return TickResult(std::variant<T, E>(std::in_place_index<1>, std::move(error)));
  }

  [[nodiscard]] bool has_value() const noexcept { return data_.index() == 0; }
  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }
  [[nodiscard]] T& value() { return std::get<0>(data_); }
  [[nodiscard]] const T& value() const { return std::get<0>(data_); }
  [[nodiscard]] E& error() { return std::get<1>(data_); }
  [[nodiscard]] const E& error() const { return std::get<1>(data_); }

 private:
  explicit TickResult(std::variant<T, E> data) : data_(std::move(data)) {}
  std::variant<T, E> data_;
};

template <class T>
concept TickContainerAccess = requires(T& container, const ScheduledTick& tick, BlockPos pos, TickTypeId kind) {
  { container.schedule(tick) } -> std::convertible_to<bool>;
  { container.has_scheduled(pos, kind) } -> std::convertible_to<bool>;
};

namespace tick_generation_detail {
template <class R>
inline constexpr bool is_container_result_v = false;
template <class Container, class Error>
inline constexpr bool is_container_result_v<TickResult<std::reference_wrapper<Container>, Error>> =
    TickContainerAccess<Container>;
} // namespace tick_generation_detail

template <class R>
concept TickContainerLookupResult = tick_generation_detail::is_container_result_v<R>;

// Lookup receives the original block position, so errors remain observable.
template <class C>
concept WorldGenTickContainers = requires(C& containers, BlockPos pos) {
  { containers.container_at(pos) } -> TickContainerLookupResult;
};

class ProtoChunkTicks {
 public:
  // First request for a type/position wins; loaded delays and priorities are kept.
  static ProtoChunkTicks from_saved(std::vector<SavedTick> ticks) {
    ProtoChunkTicks result;
    for (const SavedTick& tick : ticks) result.schedule_saved(tick);
    return result;
  }

  // Newly scheduled delays are zero; the requested priority is preserved.
  bool schedule(const ScheduledTick& tick) {
    return schedule_saved(SavedTick{tick.kind, tick.pos, 0, tick.priority});
  }

  [[nodiscard]] bool has_scheduled(BlockPos pos, TickTypeId kind) const {
    return positions_.contains({kind, pos});
  }
  [[nodiscard]] std::size_t count() const noexcept { return ticks_.size(); }

  // Game time does not affect proto delays.
  [[nodiscard]] const std::vector<SavedTick>& pack(std::int64_t /*game_time*/) const noexcept { return ticks_; }

  // Independent snapshot, matching scheduledTicks rather than pack's view.
  [[nodiscard]] std::vector<SavedTick> scheduled_ticks() const { return ticks_; }

 private:
  bool schedule_saved(const SavedTick& tick) {
    if (!positions_.insert({tick.kind, tick.pos}).second) return false;
    ticks_.push_back(tick);
    return true;
  }

  std::vector<SavedTick> ticks_;
  std::unordered_set<std::pair<TickTypeId, BlockPos>, TickKeyHash, TickKeyEq> positions_;
};

template <class C>
class WorldGenTickAccess {
 public:
  static_assert(WorldGenTickContainers<C>, "C must satisfy WorldGenTickContainers");

  using LookupResult = decltype(std::declval<C&>().container_at(std::declval<BlockPos>()));
  using Error = typename LookupResult::error_type;
  using Container = typename LookupResult::value_type::type;

  explicit WorldGenTickAccess(C containers) : containers_(std::move(containers)) {}

  [[nodiscard]] const C& containers() const noexcept { return containers_; }
  [[nodiscard]] C& containers_mut() noexcept { return containers_; }

  [[nodiscard]] TickResult<bool, Error> schedule(const ScheduledTick& tick) {
    auto lookup = containers_.container_at(tick.pos);
    if (!lookup) return TickResult<bool, Error>::err(std::move(lookup.error()));
    return TickResult<bool, Error>::ok(lookup.value().get().schedule(tick));
  }

  [[nodiscard]] TickResult<bool, Error> has_scheduled(BlockPos pos, TickTypeId kind) {
    auto lookup = containers_.container_at(pos);
    if (!lookup) return TickResult<bool, Error>::err(std::move(lookup.error()));
    return TickResult<bool, Error>::ok(lookup.value().get().has_scheduled(pos, kind));
  }

  // Generation access never reports a currently executing tick or a level count.
  [[nodiscard]] static constexpr bool will_tick_this_tick(BlockPos, TickTypeId) noexcept { return false; }
  [[nodiscard]] static constexpr std::size_t count() noexcept { return 0; }

 private:
  C containers_;
};

} // namespace facile::core
