#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "facile/core/position.hpp"

namespace facile::core {

// Marsaglia polar Gaussian, matching Java/vanilla Random.nextGaussian cache behavior.
inline double marsaglia_polar(std::optional<double>& cache, auto&& next_double) {
  if (cache.has_value()) {
    double v = *cache;
    cache.reset();
    return v;
  }
  while (true) {
    const double x = 2.0 * next_double() - 1.0;
    const double y = 2.0 * next_double() - 1.0;
    const double radius = x * x + y * y;
    if (radius >= 1.0 || radius == 0.0) continue;
    // TODO: use Java-math parity log/sqrt when jmath fdlibm/exact paths are ported.
    const double multiplier = std::sqrt(-2.0 * std::log(radius) / radius);
    cache = y * multiplier;
    return x * multiplier;
  }
}

class LegacyPositionalRandom;

// Java Edition LegacyRandom (LCG), ported from Horizon's horizon-core random.
class LegacyRandom {
public:
  static constexpr std::uint64_t kMultiplier = 0x5DEECE66DULL;
  static constexpr std::uint64_t kMask = (1ULL << 48) - 1;

  explicit LegacyRandom(std::int64_t seed = 0) { set_seed(seed); }
  static LegacyRandom from_state(std::uint64_t state) { return LegacyRandom(state, true); }

  void set_seed(std::int64_t seed) {
    state_ = (static_cast<std::uint64_t>(seed) ^ kMultiplier) & kMask;
    gaussian_.reset();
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
    return static_cast<double>(high + low) * (1.0 / 9007199254740992.0);
  }

  double next_gaussian() {
    return marsaglia_polar(gaussian_, [this] { return next_double(); });
  }

  [[nodiscard]] LegacyRandom fork() { return LegacyRandom(next_long()); }
  // Rust RandomSource::fork_positional for LegacyRandom.
  [[nodiscard]] LegacyPositionalRandom fork_positional();

  void consume_count(std::int32_t count) {
    for (std::int32_t i = 0; i < count; ++i) next_int();
  }

  std::int32_t next_int_between_inclusive(std::int32_t min, std::int32_t max) {
    return next_int_bound(max - min + 1) + min;
  }

  // Rust RandomSource::next_int_between (origin inclusive, bound exclusive).
  std::int32_t next_int_between(std::int32_t origin, std::int32_t bound) {
    if (origin >= bound) throw std::invalid_argument("bound must be positive");
    return next_int_bound(bound - origin) + origin;
  }

  double triangle(double mean, double deviation) {
    return mean + deviation * (next_double() - next_double());
  }

  float triangle_float(float mean, float deviation) {
    return mean + deviation * (next_float() - next_float());
  }

private:
  explicit LegacyRandom(std::uint64_t state, bool /*raw_state*/) : state_(state & kMask) {}

  std::uint64_t state_ = 0;
  std::optional<double> gaussian_;
};

inline std::int32_t java_string_hash(std::u16string_view name) {
  std::int32_t hash = 0;
  for (char16_t u : name) {
    hash = hash * 31 + static_cast<std::int32_t>(static_cast<std::uint16_t>(u));
  }
  return hash;
}

inline std::int32_t java_string_hash(std::string_view name) {
  // Approximation for ASCII/UTF-8 BMP subset; full UTF-16 parity should use u16string_view.
  std::int32_t hash = 0;
  for (unsigned char c : name) {
    hash = hash * 31 + static_cast<std::int32_t>(c);
  }
  return hash;
}

// Mth.getSeed: signed Java arithmetic, including initial int product.
inline constexpr std::int64_t position_seed(const BlockPos& position) {
  const std::int64_t mixed = static_cast<std::int64_t>(static_cast<std::int32_t>(position.x * 3129871)) ^
                             (static_cast<std::int64_t>(position.z) * 116129781LL) ^
                             static_cast<std::int64_t>(position.y);
  return (mixed * mixed * 42317861LL + mixed * 11LL) >> 16;
}

class LegacyPositionalRandom {
public:
  using Source = LegacyRandom;
  explicit constexpr LegacyPositionalRandom(std::int64_t seed)
      : seed_(seed), base_((static_cast<std::uint64_t>(seed) ^ LegacyRandom::kMultiplier) & LegacyRandom::kMask) {}

  [[nodiscard]] LegacyRandom at(const BlockPos& position) const {
    const auto p = static_cast<std::uint64_t>(position_seed(position)) & LegacyRandom::kMask;
    return LegacyRandom::from_state(p ^ base_);
  }

  [[nodiscard]] LegacyRandom from_seed(std::int64_t seed) const { return LegacyRandom(seed); }

  [[nodiscard]] LegacyRandom from_hash_of(std::string_view name) const {
    const auto h = static_cast<std::uint64_t>(static_cast<std::int64_t>(java_string_hash(name))) & LegacyRandom::kMask;
    return LegacyRandom::from_state(h ^ base_);
  }

  // Rust PositionalRandom::from_hash_of_utf16.
  [[nodiscard]] LegacyRandom from_hash_of_utf16(std::u16string_view name) const {
    std::int32_t hash = 0;
    for (char16_t u : name) hash = hash * 31 + static_cast<std::int32_t>(static_cast<std::uint16_t>(u));
    const auto h = static_cast<std::uint64_t>(static_cast<std::int64_t>(hash)) & LegacyRandom::kMask;
    return LegacyRandom::from_state(h ^ base_);
  }

private:
  std::int64_t seed_ = 0;
  std::uint64_t base_ = 0;
};

inline LegacyPositionalRandom LegacyRandom::fork_positional() { return LegacyPositionalRandom(next_long()); }

} // namespace facile::core
