#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "facile/core/md5.hpp"
#include "facile/core/position.hpp"
#include "facile/core/random.hpp"

namespace facile::core {

inline constexpr std::uint64_t mix_stafford13(std::uint64_t value) {
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31);
}

class XoroshiroPositionalRandom;

// Java/vanilla Xoroshiro128++ ported from Horizon's XoroshiroRandom.
class XoroshiroRandom {
public:
  static constexpr std::uint64_t kGoldenRatio = 0x9e3779b97f4a7c15ULL;
  static constexpr std::uint64_t kSilverRatio = 0x6a09e667f3bcc909ULL;

  explicit XoroshiroRandom(std::int64_t seed = 0) {
    const std::uint64_t lo = static_cast<std::uint64_t>(seed) ^ kSilverRatio;
    const std::uint64_t mixed_lo = mix_stafford13(lo);
    const std::uint64_t mixed_hi = mix_stafford13(lo + kGoldenRatio);
    if ((mixed_lo | mixed_hi) == 0) { lo_ = kGoldenRatio; hi_ = kSilverRatio; }
    else { lo_ = mixed_lo; hi_ = mixed_hi; }
  }

  void set_seed(std::int64_t seed) { *this = XoroshiroRandom(seed); }

  static XoroshiroRandom from_state(std::uint64_t lo, std::uint64_t hi) {
    XoroshiroRandom r(0);
    if ((lo | hi) == 0) { r.lo_ = kGoldenRatio; r.hi_ = kSilverRatio; }
    else { r.lo_ = lo; r.hi_ = hi; }
    return r;
  }

  [[nodiscard]] std::uint64_t lo() const { return lo_; }
  [[nodiscard]] std::uint64_t hi() const { return hi_; }

  std::int32_t next_int() { return static_cast<std::int32_t>(next_long()); }

  std::int32_t next_int_bound(std::int32_t bound) {
    if (bound <= 0) throw std::invalid_argument("bound must be positive");
    const std::uint32_t b = static_cast<std::uint32_t>(bound);
    const std::uint32_t threshold = (~b + 1U) % b; // bound.wrapping_neg() % bound
    while (true) {
      const std::uint64_t product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(next_int())) * b;
      if (static_cast<std::uint32_t>(product) >= threshold) return static_cast<std::int32_t>(product >> 32);
    }
  }

  std::int64_t next_long() {
    const std::uint64_t lo = lo_;
    const std::uint64_t hi = hi_ ^ lo;
    const std::uint64_t result = rotl(lo + hi_, 17) + lo; // lo.rotate_left(17).wrapping_add(lo); uses original hi_
    lo_ = rotl(lo, 49) ^ hi ^ (hi << 21);
    hi_ = rotl(hi, 28);
    return static_cast<std::int64_t>(result);
  }

  bool next_boolean() { return (next_long() & 1) != 0; }

  float next_float() {
    return static_cast<float>(static_cast<std::uint64_t>(next_long()) >> 40) * (1.0f / 16777216.0f);
  }

  double next_double() {
    return static_cast<double>(static_cast<std::uint64_t>(next_long()) >> 11) * (1.0 / 9007199254740992.0);
  }

  double next_gaussian() { return marsaglia_polar(gaussian_, [this] { return next_double(); }); }

  [[nodiscard]] XoroshiroRandom fork() {
    const auto lo = static_cast<std::uint64_t>(next_long());
    const auto hi = static_cast<std::uint64_t>(next_long());
    return XoroshiroRandom::from_state(lo, hi);
  }

  [[nodiscard]] XoroshiroPositionalRandom fork_positional();

private:
  [[nodiscard]] static std::uint64_t rotl(std::uint64_t v, unsigned n) { return (v << n) | (v >> (64 - n)); }

  std::uint64_t lo_ = 0;
  std::uint64_t hi_ = 0;
  std::optional<double> gaussian_;
};

class XoroshiroPositionalRandom {
public:
  using Source = XoroshiroRandom;
  constexpr XoroshiroPositionalRandom(std::uint64_t lo, std::uint64_t hi) : lo_(lo), hi_(hi) {}

  [[nodiscard]] XoroshiroRandom at(const BlockPos& position) const {
    return XoroshiroRandom::from_state(static_cast<std::uint64_t>(position_seed(position)) ^ lo_, hi_);
  }

  [[nodiscard]] XoroshiroRandom from_seed(std::int64_t seed) const {
    const auto u = static_cast<std::uint64_t>(seed);
    return XoroshiroRandom::from_state(u ^ lo_, u ^ hi_);
  }

  [[nodiscard]] XoroshiroRandom from_hash_of(std::string_view name) const {
    auto [lo, hi] = seed_from_hash(name);
    return XoroshiroRandom::from_state(lo ^ lo_, hi ^ hi_);
  }

  // Rust PositionalRandom::from_hash_of_utf16.
  [[nodiscard]] XoroshiroRandom from_hash_of_utf16(std::u16string_view name) const {
    auto [lo, hi] = seed_from_hash_utf16(std::vector<std::uint16_t>(name.begin(), name.end()));
    return XoroshiroRandom::from_state(lo ^ lo_, hi ^ hi_);
  }

private:
  std::uint64_t lo_ = 0;
  std::uint64_t hi_ = 0;
};

inline XoroshiroPositionalRandom XoroshiroRandom::fork_positional() {
  const auto lo = static_cast<std::uint64_t>(next_long());
  const auto hi = static_cast<std::uint64_t>(next_long());
  return XoroshiroPositionalRandom(lo, hi);
}

} // namespace facile::core
