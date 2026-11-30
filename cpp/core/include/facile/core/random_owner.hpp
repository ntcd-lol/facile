#pragma once

#include <concepts>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "facile/core/position.hpp"
#include "facile/core/random.hpp"

namespace facile::core {

// Rust's InvalidBound, thrown before any draw is made.
struct InvalidBound : std::invalid_argument {
  InvalidBound() : std::invalid_argument("bound must be positive") {}
};

namespace detail {

inline std::int32_t i32_wrapping_add(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

inline std::int32_t i32_wrapping_sub(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

// Rust encodes &str as UTF-16 before Java's string hash.
inline std::u16string utf8_to_utf16(std::string_view text) {
  std::u16string out;
  out.reserve(text.size());
  std::size_t i = 0;
  while (i < text.size()) {
    const auto lead = static_cast<unsigned char>(text[i]);
    if (lead < 0x80U) {
      out.push_back(static_cast<char16_t>(lead));
      ++i;
      continue;
    }
    std::uint32_t cp = 0;
    int extra = 0;
    if ((lead & 0xE0U) == 0xC0U) {
      cp = lead & 0x1FU;
      extra = 1;
    } else if ((lead & 0xF0U) == 0xE0U) {
      cp = lead & 0x0FU;
      extra = 2;
    } else if ((lead & 0xF8U) == 0xF0U) {
      cp = lead & 0x07U;
      extra = 3;
    } else {
      out.push_back(static_cast<char16_t>(0xFFFD));
      ++i;
      continue;
    }
    if (i + static_cast<std::size_t>(extra) >= text.size()) {
      out.push_back(static_cast<char16_t>(0xFFFD));
      break;
    }
    bool valid = true;
    for (int k = 1; k <= extra; ++k) {
      const auto byte = static_cast<unsigned char>(text[i + static_cast<std::size_t>(k)]);
      if ((byte & 0xC0U) != 0x80U) {
        valid = false;
        break;
      }
      cp = (cp << 6) | (byte & 0x3FU);
    }
    if (!valid) {
      out.push_back(static_cast<char16_t>(0xFFFD));
      ++i;
      continue;
    }
    i += static_cast<std::size_t>(extra) + 1;
    if (cp <= 0xFFFFU) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000U;
      out.push_back(static_cast<char16_t>(0xD800U + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00U + (cp & 0x3FFU)));
    }
  }
  return out;
}

// Shared RandomSource forwarding; owner types stay distinct by inheritance.
class owner_random_core {
 public:
  void set_seed(std::int64_t seed) { random_.set_seed(seed); }

  [[nodiscard]] std::int32_t next_int() { return random_.next_int(); }

  [[nodiscard]] std::int32_t next_int_bound(std::int32_t bound) {
    if (bound <= 0) throw InvalidBound{};
    return random_.next_int_bound(bound);
  }

  [[nodiscard]] std::int64_t next_long() { return random_.next_long(); }
  [[nodiscard]] bool next_boolean() { return random_.next_boolean(); }
  [[nodiscard]] float next_float() { return random_.next_float(); }
  [[nodiscard]] double next_double() { return random_.next_double(); }
  [[nodiscard]] double next_gaussian() { return random_.next_gaussian(); }

  void consume_count(std::int32_t count) {
    for (std::int32_t i = 0; i < count; ++i) random_.next_int();
  }

  [[nodiscard]] std::int32_t next_int_between_inclusive(std::int32_t min, std::int32_t max) {
    const auto bound = i32_wrapping_add(i32_wrapping_sub(max, min), 1);
    return i32_wrapping_add(next_int_bound(bound), min);
  }

  [[nodiscard]] std::int32_t next_int_between(std::int32_t origin, std::int32_t bound) {
    if (origin >= bound) throw InvalidBound{};
    return i32_wrapping_add(next_int_bound(i32_wrapping_sub(bound, origin)), origin);
  }

  [[nodiscard]] double triangle(double mean, double deviation) {
    // Sequence the draws: C++ leaves binary operands unsequenced.
    const double a = next_double();
    const double b = next_double();
    return mean + deviation * (a - b);
  }

  [[nodiscard]] float triangle_float(float mean, float deviation) {
    const float a = next_float();
    const float b = next_float();
    return mean + deviation * (a - b);
  }

  [[nodiscard]] std::uint64_t state() const noexcept { return random_.state(); }
  [[nodiscard]] LegacyRandom& legacy() noexcept { return random_; }
  [[nodiscard]] const LegacyRandom& legacy() const noexcept { return random_; }

 protected:
  explicit owner_random_core(LegacyRandom random) : random_(std::move(random)) {}
  ~owner_random_core() = default;

 private:
  LegacyRandom random_;
};

} // namespace detail

template <class T>
concept OwnerRandomSource = std::derived_from<T, detail::owner_random_core>;

class EntityPositional;
class LevelPositional;

// Vanilla's Entity.random: draws exactly like the LegacyRandom it wraps.
class EntityRandom : public detail::owner_random_core {
 public:
  [[nodiscard]] static EntityRandom own(LegacyRandom random) { return EntityRandom(std::move(random)); }

  [[nodiscard]] EntityPositional fork_positional();
  [[nodiscard]] EntityRandom fork() { return EntityRandom(this->legacy().fork()); }

 private:
  friend class EntityPositional;
  explicit EntityRandom(LegacyRandom random) : owner_random_core(std::move(random)) {}
};

// Vanilla's Level.random: same draws, distinct type from EntityRandom.
class LevelRandom : public detail::owner_random_core {
 public:
  [[nodiscard]] static LevelRandom for_level(LegacyRandom random) { return LevelRandom(std::move(random)); }

  [[nodiscard]] LevelPositional fork_positional();
  [[nodiscard]] LevelRandom fork() { return LevelRandom(this->legacy().fork()); }

 private:
  friend class LevelPositional;
  explicit LevelRandom(LegacyRandom random) : owner_random_core(std::move(random)) {}
};

// fork_positional's factory. Its sources are typed as the owner without being it.
class EntityPositional {
 public:
  [[nodiscard]] EntityRandom at(const BlockPos& position) const { return EntityRandom(random_.at(position)); }

  // from_seed ignores the factory base, as in Rust and vanilla.
  [[nodiscard]] EntityRandom from_seed(std::int64_t seed) const { return EntityRandom(random_.from_seed(seed)); }

  [[nodiscard]] EntityRandom from_hash_of(std::string_view name) const {
    return EntityRandom(random_.from_hash_of_utf16(detail::utf8_to_utf16(name)));
  }
  [[nodiscard]] EntityRandom from_hash_of_utf16(std::u16string_view name) const {
    return EntityRandom(random_.from_hash_of_utf16(name));
  }

  [[nodiscard]] std::int64_t seed() const noexcept { return seed_; }
  [[nodiscard]] const LegacyPositionalRandom& legacy() const noexcept { return random_; }

  friend bool operator==(const EntityPositional& a, const EntityPositional& b) noexcept {
    return a.seed_ == b.seed_;
  }

 private:
  friend class EntityRandom;
  explicit EntityPositional(std::int64_t seed) : seed_(seed), random_(seed) {}

  std::int64_t seed_ = 0;
  LegacyPositionalRandom random_;
};

class LevelPositional {
 public:
  [[nodiscard]] LevelRandom at(const BlockPos& position) const { return LevelRandom(random_.at(position)); }

  // from_seed ignores the factory base, as in Rust and vanilla.
  [[nodiscard]] LevelRandom from_seed(std::int64_t seed) const { return LevelRandom(random_.from_seed(seed)); }

  [[nodiscard]] LevelRandom from_hash_of(std::string_view name) const {
    return LevelRandom(random_.from_hash_of_utf16(detail::utf8_to_utf16(name)));
  }
  [[nodiscard]] LevelRandom from_hash_of_utf16(std::u16string_view name) const {
    return LevelRandom(random_.from_hash_of_utf16(name));
  }

  [[nodiscard]] std::int64_t seed() const noexcept { return seed_; }
  [[nodiscard]] const LegacyPositionalRandom& legacy() const noexcept { return random_; }

  friend bool operator==(const LevelPositional& a, const LevelPositional& b) noexcept {
    return a.seed_ == b.seed_;
  }

 private:
  friend class LevelRandom;
  explicit LevelPositional(std::int64_t seed) : seed_(seed), random_(seed) {}

  std::int64_t seed_ = 0;
  LegacyPositionalRandom random_;
};

// Rust's RandomSource::fork_positional consumes one next_long, then seeds a typed factory.
inline EntityPositional EntityRandom::fork_positional() {
  return EntityPositional(this->legacy().next_long());
}

inline LevelPositional LevelRandom::fork_positional() {
  return LevelPositional(this->legacy().next_long());
}

} // namespace facile::core
