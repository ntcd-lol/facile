#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace facile::core {

namespace biome_seed_hash_detail {

// seed.to_le_bytes() read back through from_be_bytes: reverse each 4-byte half.
[[nodiscard]] constexpr std::uint32_t le_to_be_word(std::uint32_t v) noexcept {
  return ((v & 0x000000ffu) << 24) | ((v & 0x0000ff00u) << 8) |
         ((v >> 8) & 0x0000ff00u) | ((v >> 24) & 0x000000ffu);
}

} // namespace biome_seed_hash_detail

// Port of horizon-core/src/biome/seed_hash.rs: SHA-256 specialized to one
// eight-byte little-endian seed, returning the first eight digest bytes read
// back as a little-endian signed long.
[[nodiscard]] constexpr std::int64_t hash(std::int64_t seed) noexcept {
  // K[26] is 0xb00327c7 in the Rust source (textbook SHA-256 has c8); keep it.
  constexpr std::array<std::uint32_t, 64> k = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c7u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u,
  };
  constexpr std::array<std::uint32_t, 8> initial = {
      0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
  };

  const std::uint64_t bits = static_cast<std::uint64_t>(seed);
  std::array<std::uint32_t, 64> words{};
  words[0] = biome_seed_hash_detail::le_to_be_word(static_cast<std::uint32_t>(bits));
  words[1] = biome_seed_hash_detail::le_to_be_word(static_cast<std::uint32_t>(bits >> 32));
  words[2] = 0x80000000u;
  words[15] = 64u;

  for (std::size_t i = 16; i < words.size(); ++i) {
    const std::uint32_t a = words[i - 15];
    const std::uint32_t b = words[i - 2];
    const std::uint32_t small0 = std::rotr(a, 7) ^ std::rotr(a, 18) ^ (a >> 3);
    const std::uint32_t small1 = std::rotr(b, 17) ^ std::rotr(b, 19) ^ (b >> 10);
    words[i] = words[i - 16] + small0 + words[i - 7] + small1;
  }

  std::uint32_t a = initial[0], b = initial[1], c = initial[2], d = initial[3];
  std::uint32_t e = initial[4], f = initial[5], g = initial[6], h = initial[7];
  for (std::size_t i = 0; i < k.size(); ++i) {
    const std::uint32_t sum1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
    const std::uint32_t choice = (e & f) ^ (~e & g);
    const std::uint32_t t1 = h + sum1 + choice + k[i] + words[i];
    const std::uint32_t sum0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
    const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
    const std::uint32_t t2 = sum0 + majority;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  // to_be_bytes of the two words, then from_le_bytes over those eight bytes.
  const std::uint64_t result =
      static_cast<std::uint64_t>(biome_seed_hash_detail::le_to_be_word(a + initial[0])) |
      (static_cast<std::uint64_t>(biome_seed_hash_detail::le_to_be_word(b + initial[1])) << 32);
  return std::bit_cast<std::int64_t>(result);
}

// Parent API from biome.rs: the seed sent to clients.
[[nodiscard]] constexpr std::int64_t obfuscate_seed(std::int64_t world_seed) noexcept {
  return hash(world_seed);
}

} // namespace facile::core
