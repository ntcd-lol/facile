#pragma once

// Entry point for crates/horizon-core/src/random/hash.rs.
// The MD5 block function and the two public seed helpers are already ported in
// facile/core/md5.hpp; including it here keeps a single definition in the
// namespace (Rust's module had the same three pieces).

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "facile/core/java_string.hpp"
#include "facile/core/md5.hpp"

namespace facile::core {

// Rust: fn seed(digest: [u8; 16]) -> [u64; 2], two big-endian halves.
[[nodiscard]] inline std::array<std::uint64_t, 2> seed_from_digest(
    const std::array<std::uint8_t, 16>& digest) {
  std::uint64_t lo = 0;
  std::uint64_t hi = 0;
  for (std::size_t i = 0; i < 8; ++i) lo = (lo << 8) | digest[i];
  for (std::size_t i = 8; i < 16; ++i) hi = (hi << 8) | digest[i];
  return {lo, hi};
}

// Rust: seed_from_hash_utf16(&[u16]) for callers holding a u16string_view.
// Malformed surrogates become '?' via JavaString, as char::decode_utf16 does.
[[nodiscard]] inline std::array<std::uint64_t, 2> seed_from_hash_utf16(std::u16string_view name) {
  return seed_from_hash_utf16(std::vector<std::uint16_t>(name.begin(), name.end()));
}

}  // namespace facile::core
