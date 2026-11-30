#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

#include "facile/core/random.hpp"
#include "facile/core/xoroshiro.hpp"

namespace facile::core {

// Wrapping i64 arithmetic helpers to avoid signed overflow UB (Java/Rust wrapping semantics).
[[nodiscard]] inline std::int64_t wrap_add_i64(std::int64_t a, std::int64_t b) {
  return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) + static_cast<std::uint64_t>(b));
}
[[nodiscard]] inline std::int64_t wrap_mul_i64(std::int64_t a, std::int64_t b) {
  return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) * static_cast<std::uint64_t>(b));
}
[[nodiscard]] inline std::int64_t wrap_xor_i64(std::int64_t a, std::int64_t b) {
  return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) ^ static_cast<std::uint64_t>(b));
}

// WorldgenSource adapter bit sampling, ported from Horizon's random/worldgen.rs.
[[nodiscard]] inline int worldgen_bits(LegacyRandom& source, int count) { return source.next(static_cast<std::uint32_t>(count)); }
[[nodiscard]] inline int worldgen_bits(XoroshiroRandom& source, int count) {
  return static_cast<int>(static_cast<std::uint64_t>(source.next_long()) >> (64 - count));
}

template <class P> class WorldgenPositional;

// Legacy bit-sampling adapter for vanilla world-generation random stream.
template <class Source>
class WorldgenRandom {
public:
  explicit WorldgenRandom(Source source) : source_(std::move(source)), wrapped_(true) {}
  static WorldgenRandom plain(Source source) {
    WorldgenRandom r(std::move(source));
    r.wrapped_ = false;
    return r;
  }

  [[nodiscard]] int count() const { return count_; }
  [[nodiscard]] bool wrapped() const { return wrapped_; }
  [[nodiscard]] Source& source() { return source_; }
  [[nodiscard]] const Source& source() const { return source_; }

  int next_bits(int bits) {
    if (wrapped_) count_ += 1;
    return worldgen_bits(source_, bits);
  }

  std::int64_t set_decoration_seed(std::int64_t seed, std::int32_t x, std::int32_t z) {
    set_seed(seed);
    const std::int64_t a = next_long() | 1;
    const std::int64_t b = next_long() | 1;
    const std::int64_t sum = wrap_add_i64(wrap_mul_i64(x, a), wrap_mul_i64(z, b));
    const std::int64_t mixed = wrap_xor_i64(sum, seed);
    set_seed(mixed);
    return mixed;
  }

  void set_feature_seed(std::int64_t seed, std::int32_t index, std::int32_t step) {
    const std::int64_t v = wrap_add_i64(wrap_add_i64(seed, index), wrap_mul_i64(step, 10000LL));
    set_seed(v);
  }

  void set_large_feature_seed(std::int64_t seed, std::int32_t x, std::int32_t z) {
    set_seed(seed);
    const std::int64_t a = next_long();
    const std::int64_t b = next_long();
    const std::int64_t mixed = wrap_xor_i64(wrap_xor_i64(wrap_mul_i64(x, a), wrap_mul_i64(z, b)), seed);
    set_seed(mixed);
  }

  void set_large_feature_with_salt(std::int64_t seed, std::int32_t x, std::int32_t z, std::int32_t salt) {
    const std::int64_t xp = wrap_mul_i64(x, 341873128712LL);
    const std::int64_t zp = wrap_mul_i64(z, 132897987541LL);
    const std::int64_t v = wrap_add_i64(wrap_add_i64(wrap_add_i64(xp, zp), seed), salt);
    set_seed(v);
  }

  void set_seed(std::int64_t seed) { source_.set_seed(seed); }

  std::int32_t next_int() {
    if (wrapped_) return next_bits(32);
    return source_.next_int();
  }

  std::int32_t next_int_bound(std::int32_t bound) {
    if (bound <= 0) throw std::invalid_argument("bound must be positive");
    if (!wrapped_) return source_.next_int_bound(bound);
    if ((bound & (bound - 1)) == 0) return static_cast<std::int32_t>((static_cast<std::int64_t>(bound) * next_bits(31)) >> 31);
    while (true) {
      const std::int32_t bits = next_bits(31);
      const std::int32_t value = bits % bound;
      const std::int32_t wrapped = static_cast<std::int32_t>(static_cast<std::uint32_t>(bits) - static_cast<std::uint32_t>(value) +
                                                              static_cast<std::uint32_t>(bound - 1));
      if (wrapped >= 0) return value;
    }
  }

  std::int64_t next_long() {
    if (!wrapped_) return source_.next_long();
    const std::int64_t high = static_cast<std::int64_t>(next_bits(32)) << 32;
    return wrap_add_i64(high, next_bits(32));
  }

  bool next_boolean() {
    if (wrapped_) return next_bits(1) != 0;
    return source_.next_boolean();
  }

  float next_float() {
    if (wrapped_) return static_cast<float>(next_bits(24)) * (1.0f / 16777216.0f);
    return source_.next_float();
  }

  double next_double() {
    if (!wrapped_) return source_.next_double();
    const std::int64_t bits = (static_cast<std::int64_t>(next_bits(26)) << 27) + next_bits(27);
    return static_cast<double>(bits) * (1.0 / 9007199254740992.0);
  }

  double next_gaussian() {
    if (!wrapped_) return source_.next_gaussian();
    return marsaglia_polar(gaussian_, [this] { return next_double(); });
  }

  // RandomSource convenience methods (ported).
  void consume_count(std::int32_t count) { for (std::int32_t i = 0; i < count; ++i) next_int(); }
  std::int32_t next_int_between_inclusive(std::int32_t min, std::int32_t max) { return next_int_bound(max - min + 1) + min; }
  std::int32_t next_int_between(std::int32_t origin, std::int32_t bound) {
    if (origin >= bound) throw std::invalid_argument("bound must be positive");
    return next_int_bound(bound - origin) + origin;
  }
  double triangle(double mean, double deviation) { return mean + deviation * (next_double() - next_double()); }
  float triangle_float(float mean, float deviation) { return mean + deviation * (next_float() - next_float()); }

  [[nodiscard]] WorldgenRandom fork() { return WorldgenRandom::plain(source_.fork()); }

  // Rust WorldgenRandom::fork_positional -> WorldgenPositional<Source::Positional>.
  [[nodiscard]] auto fork_positional() -> WorldgenPositional<decltype(std::declval<Source&>().fork_positional())> {
    return WorldgenPositional<decltype(std::declval<Source&>().fork_positional())>(source_.fork_positional());
  }

private:
  Source source_;
  int count_ = 0;
  bool wrapped_ = true;
  std::optional<double> gaussian_;
};

// WorldgenPositional: positional factory producing plain WorldgenRandom sources.
template <class P>
class WorldgenPositional {
public:
  using Source = typename P::Source;
  explicit WorldgenPositional(P p) : p_(std::move(p)) {}

  [[nodiscard]] WorldgenRandom<Source> at(const BlockPos& position) const { return WorldgenRandom<Source>::plain(p_.at(position)); }
  [[nodiscard]] WorldgenRandom<Source> from_seed(std::int64_t seed) const { return WorldgenRandom<Source>::plain(p_.from_seed(seed)); }
  [[nodiscard]] WorldgenRandom<Source> from_hash_of(std::string_view name) const { return WorldgenRandom<Source>::plain(p_.from_hash_of(name)); }
  [[nodiscard]] WorldgenRandom<Source> from_hash_of_utf16(std::u16string_view name) const { return WorldgenRandom<Source>::plain(p_.from_hash_of_utf16(name)); }

private:
  P p_;
};

// Ported slime chunk random.
[[nodiscard]] inline LegacyRandom slime_chunk_random(std::int32_t x, std::int32_t z, std::int64_t seed, std::int64_t salt) {
  const std::int64_t xi = x;
  const std::int64_t zi = z;
  std::int64_t mixed = wrap_add_i64(seed, wrap_mul_i64(wrap_mul_i64(xi, xi), 4987142LL));
  mixed = wrap_add_i64(mixed, wrap_mul_i64(xi, 5947611LL));
  mixed = wrap_add_i64(mixed, wrap_mul_i64(wrap_mul_i64(zi, zi), 4392871LL));
  mixed = wrap_add_i64(mixed, wrap_mul_i64(zi, 389711LL));
  mixed = wrap_xor_i64(mixed, salt);
  return LegacyRandom(mixed);
}

} // namespace facile::core
