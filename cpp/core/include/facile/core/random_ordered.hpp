#pragma once

// Port of horizon-core's random/ordered.rs: one LegacyRandom stream shared by lanes
// that each run their items in list order. The C++ LegacyRandom in random.hpp has no
// gate slot, so this header carries its own gated legacy stream with the same LCG
// and Gaussian cache semantics.

#include "facile/core/random.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace facile::core {

class OrderedDraws;
class OrderedLegacyRandom;
class LaneDone;

namespace detail {

inline constexpr std::size_t kLaneFinished = std::numeric_limits<std::size_t>::max();

// C++20 has no standard spin hint; a signal fence is the portable approximation.
inline void spin_or_yield(std::uint32_t& spins) noexcept {
  ++spins;
  if (spins < 64) {
    std::atomic_signal_fence(std::memory_order_relaxed);
  } else {
    std::this_thread::yield();
  }
}

struct OrderedGate {
  std::shared_ptr<OrderedDraws> draws;
  std::size_t lane = 0;
  std::size_t item = 0;
  bool held = false;

  std::pair<std::uint64_t, std::optional<double>> take();
};

template <class To, class From>
To bit_cast_value(From value) noexcept {
  static_assert(sizeof(To) == sizeof(From));
  To out;
  std::memcpy(&out, &value, sizeof(out));
  return out;
}

} // namespace detail

class OrderedDraws : public std::enable_shared_from_this<OrderedDraws> {
private:
  struct PrivateTag {};

public:
  static std::shared_ptr<OrderedDraws> create(const OrderedLegacyRandom& random, std::size_t lanes);

  OrderedDraws(PrivateTag, const OrderedLegacyRandom& random, std::size_t lanes);

  OrderedLegacyRandom lane(std::size_t lane);
  [[nodiscard]] OrderedLegacyRandom finish() const;
  void wait_past(std::size_t lane, std::size_t item) const;

private:
  friend struct detail::OrderedGate;
  friend class OrderedLegacyRandom;
  friend class LaneDone;

  void wait_for_turn(std::size_t lane, std::size_t item) const;

  mutable std::mutex mutex_;
  std::pair<std::uint64_t, std::optional<double>> state_;
  std::vector<std::atomic<std::size_t>> lanes_;
};

// Marks a lane finished on destruction, including when a thread unwinds.
class LaneDone {
public:
  LaneDone(const LaneDone&) = delete;
  LaneDone& operator=(const LaneDone&) = delete;

  LaneDone(LaneDone&& other) noexcept
      : draws_(std::move(other.draws_)), lane_(other.lane_) {}

  LaneDone& operator=(LaneDone&& other) noexcept {
    if (this != &other) {
      release();
      draws_ = std::move(other.draws_);
      lane_ = other.lane_;
    }
    return *this;
  }

  ~LaneDone() { release(); }

private:
  friend class OrderedLegacyRandom;

  LaneDone(std::shared_ptr<OrderedDraws> draws, std::size_t lane)
      : draws_(std::move(draws)), lane_(lane) {}

  void release() {
    if (draws_) {
      draws_->lanes_[lane_].store(detail::kLaneFinished, std::memory_order_release);
      draws_.reset();
    }
  }

  std::shared_ptr<OrderedDraws> draws_;
  std::size_t lane_ = 0;
};

// A LegacyRandom with the ordered-stream gate used by ordered.rs. Copies drop the
// gate, matching Rust's Clone for LegacyRandom.
class OrderedLegacyRandom {
public:
  static constexpr std::uint64_t kMultiplier = 0x5DEECE66DULL;
  static constexpr std::uint64_t kMask = (1ULL << 48) - 1;

  OrderedLegacyRandom() { set_seed(0); }

  OrderedLegacyRandom(const OrderedLegacyRandom& other)
      : state_(other.state_), gaussian_(other.gaussian_) {}

  OrderedLegacyRandom(OrderedLegacyRandom&&) noexcept = default;

  OrderedLegacyRandom& operator=(const OrderedLegacyRandom& other) {
    if (this != &other) {
      state_ = other.state_;
      gaussian_ = other.gaussian_;
      gate_.reset();
    }
    return *this;
  }

  OrderedLegacyRandom& operator=(OrderedLegacyRandom&&) noexcept = default;

  explicit OrderedLegacyRandom(std::int64_t seed) { set_seed(seed); }

  static OrderedLegacyRandom from_state(std::uint64_t state) {
    OrderedLegacyRandom result;
    result.state_ = state;
    result.gaussian_.reset();
    return result;
  }

  [[nodiscard]] std::uint64_t state() const { return state_; }

  void set_seed(std::int64_t seed) {
    sync();
    state_ = (static_cast<std::uint64_t>(seed) ^ kMultiplier) & kMask;
    gaussian_.reset();
  }

  std::int32_t next(std::uint32_t bits) {
    sync();
    state_ = (state_ * kMultiplier + 11ULL) & kMask;
    return static_cast<std::int32_t>(state_ >> (48U - bits));
  }

  std::int32_t next_int() { return next(32); }

  std::int32_t next_int_bound(std::int32_t bound) {
    if (bound <= 0) {
      throw std::invalid_argument("bound must be positive");
    }
    if ((bound & (bound - 1)) == 0) {
      return static_cast<std::int32_t>((static_cast<std::int64_t>(bound) * static_cast<std::int64_t>(next(31))) >> 31);
    }
    for (;;) {
      const std::int32_t bits = next(31);
      const std::int32_t value = bits % bound;
      // Java's signed overflow is part of the rejection rule.
      if (static_cast<std::int32_t>(static_cast<std::uint32_t>(bits - value) + static_cast<std::uint32_t>(bound - 1)) >= 0) {
        return value;
      }
    }
  }

  std::int64_t next_long() {
    const std::int32_t high = next(32);
    const std::int32_t low = next(32);
    // Java sign-extends the low int before the (wrapping) addition.
    const std::uint64_t bits = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(high)) << 32)
                             + static_cast<std::uint64_t>(static_cast<std::int64_t>(low));
    return detail::bit_cast_value<std::int64_t>(bits);
  }

  bool next_boolean() { return next(1) != 0; }

  float next_float() { return static_cast<float>(next(24)) * (1.0f / 16777216.0f); }

  double next_double() {
    const std::int64_t value = (static_cast<std::int64_t>(next(26)) << 27) + static_cast<std::int64_t>(next(27));
    return static_cast<double>(value) * (1.0 / 9007199254740992.0);
  }

  double next_gaussian() {
    sync();
    return marsaglia_polar(gaussian_, [this] { return next_double(); });
  }

  [[nodiscard]] OrderedLegacyRandom fork() { return OrderedLegacyRandom(next_long()); }

  [[nodiscard]] LegacyPositionalRandom fork_positional() { return LegacyPositionalRandom(next_long()); }

  void consume_count(std::int32_t count) {
    for (std::int32_t i = 0; i < count; ++i) next_int();
  }

  std::int32_t next_int_between(std::int32_t origin, std::int32_t bound) {
    if (origin >= bound) throw std::invalid_argument("bound must be positive");
    const auto span = static_cast<std::uint32_t>(bound) - static_cast<std::uint32_t>(origin);
    const auto drawn = next_int_bound(detail::bit_cast_value<std::int32_t>(span));
    return detail::bit_cast_value<std::int32_t>(
        static_cast<std::uint32_t>(drawn) + static_cast<std::uint32_t>(origin));
  }

  std::int32_t next_int_between_inclusive(std::int32_t min, std::int32_t max) {
    const auto span = static_cast<std::uint32_t>(max) - static_cast<std::uint32_t>(min) + 1u;
    const auto drawn = next_int_bound(detail::bit_cast_value<std::int32_t>(span));
    return detail::bit_cast_value<std::int32_t>(
        static_cast<std::uint32_t>(drawn) + static_cast<std::uint32_t>(min));
  }

  double triangle(double mean, double deviation) {
    return mean + deviation * (next_double() - next_double());
  }

  float triangle_float(float mean, float deviation) {
    return mean + deviation * (next_float() - next_float());
  }

  void begin_item(std::size_t item) {
    if (gate_) {
      gate_->item = item;
      gate_->draws->lanes_[gate_->lane].store(item, std::memory_order_release);
    }
  }

  void end_item() {
    if (gate_ && gate_->held) {
      std::lock_guard<std::mutex> lock(gate_->draws->mutex_);
      gate_->draws->state_ = {state_, gaussian_};
      gate_->held = false;
    }
  }

  void finish_lane() {
    end_item();
    if (gate_) {
      gate_->draws->lanes_[gate_->lane].store(detail::kLaneFinished, std::memory_order_release);
    }
  }

  [[nodiscard]] std::optional<LaneDone> lane_done() const {
    if (!gate_) return std::nullopt;
    return LaneDone(gate_->draws, gate_->lane);
  }

private:
  friend class OrderedDraws;

  static OrderedLegacyRandom from_shared(std::uint64_t state, std::optional<double> gaussian) {
    OrderedLegacyRandom result;
    result.state_ = state;
    result.gaussian_ = gaussian;
    return result;
  }

  void sync() {
    if (gate_ && !gate_->held) {
      auto shared = gate_->take();
      state_ = shared.first;
      gaussian_ = shared.second;
    }
  }

  std::uint64_t state_ = 0;
  std::optional<double> gaussian_;
  std::optional<detail::OrderedGate> gate_;
};

inline std::pair<std::uint64_t, std::optional<double>> detail::OrderedGate::take() {
  draws->wait_for_turn(lane, item);
  held = true;
  std::lock_guard<std::mutex> lock(draws->mutex_);
  return draws->state_;
}

inline std::shared_ptr<OrderedDraws> OrderedDraws::create(const OrderedLegacyRandom& random, std::size_t lanes) {
  return std::make_shared<OrderedDraws>(PrivateTag{}, random, lanes);
}

inline OrderedDraws::OrderedDraws(PrivateTag, const OrderedLegacyRandom& random, std::size_t lanes)
    : state_{random.state_, random.gaussian_}, lanes_(lanes) {
  for (auto& at : lanes_) at.store(0, std::memory_order_relaxed);
}

inline void OrderedDraws::wait_for_turn(std::size_t lane, std::size_t item) const {
  std::uint32_t spins = 0;
  for (;;) {
    bool ready = true;
    for (std::size_t k = 0; k < lanes_.size(); ++k) {
      if (k != lane && lanes_[k].load(std::memory_order_acquire) <= item) {
        ready = false;
        break;
      }
    }
    if (ready) return;
    detail::spin_or_yield(spins);
  }
}

inline void OrderedDraws::wait_past(std::size_t lane, std::size_t item) const {
  std::uint32_t spins = 0;
  while (lanes_[lane].load(std::memory_order_acquire) <= item) {
    detail::spin_or_yield(spins);
  }
}

inline OrderedLegacyRandom OrderedDraws::lane(std::size_t lane) {
  auto result = OrderedLegacyRandom::from_state(0);
  result.gate_ = detail::OrderedGate{shared_from_this(), lane, 0, false};
  return result;
}

inline OrderedLegacyRandom OrderedDraws::finish() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return OrderedLegacyRandom::from_shared(state_.first, state_.second);
}

} // namespace facile::core
