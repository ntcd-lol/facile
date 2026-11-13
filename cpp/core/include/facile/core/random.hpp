#pragma once

#include <cstdint>
#include <stdexcept>

namespace facile::core {

// Java Edition's LegacyRandom (LCG) core, used for many gameplay/worldgen streams.
// Bootstrap implementation: core next* methods and 48-bit state parity for common cases.
class LegacyRandom {
public:
  static constexpr std::uint64_t kMultiplier = 0x5DEECE66DULL;
  static constexpr std::uint64_t kMask = (1ULL << 48) - 1;

  explicit LegacyRandom(std::int64_t seed = 0) { set_seed(seed); }
  explicit LegacyRandom(std::uint64_t state, bool /*raw_state*/) : state_(state & kMask) {}

  void set_seed(std::int64_t seed) {
    state_ = (static_cast<std::uint64_t>(seed) ^ kMultiplier) & kMask;
    have_gaussian_ = false;
  }

  [[nodiscard]] std::uint64_t state() const { return state_; }

  std::int32_t next(std::uint32_t bits) {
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
    while (true) {
      const std::int32_t bits = next(31);
      const std::int32_t value = bits % bound;
      // Java signed overflow rejection rule.
      if (static_cast<std::int32_t>(static_cast<std::uint32_t>(bits - value) + static_cast<std::uint32_t>(bound - 1)) >= 0) {
        return value;
      }
    }
  }

  std::int64_t next_long() {
    const std::int64_t high = static_cast<std::int64_t>(next(32)) << 32;
    const std::int64_t low = static_cast<std::int64_t>(next(32)); // sign-extended, as in Java
    return high + low;
  }

  bool next_boolean() { return next(1) != 0; }

  float next_float() { return static_cast<float>(next(24)) * (1.0f / 16777216.0f); }

  double next_double() {
    const std::int64_t high = static_cast<std::int64_t>(next(26)) << 27;
    const std::int64_t low = static_cast<std::int64_t>(next(27));
    return static_cast<double>(high + low) * (1.0 / static_cast<double>(1ULL << 53));
  }

private:
  std::uint64_t state_ = 0;
  bool have_gaussian_ = false; // reserved for future gaussian parity support
  [[maybe_unused]] double next_gaussian_ = 0.0;
};

} // namespace facile::core
