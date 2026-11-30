#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "facile/core/java_string.hpp"

namespace facile::core {

// Minimal MD5 port from Horizon's horizon-core random/hash.rs (RFC1321 vectors), internal seed transform.
class Md5 {
public:
  Md5() = default;

  void update(const std::uint8_t* input, std::size_t len) {
    bytes_ += len;
    if (used_ != 0) {
      const std::size_t count = std::min(64 - used_, len);
      std::memcpy(buffer_.data() + used_, input, count);
      used_ += count;
      input += count;
      len -= count;
      if (used_ != 64) return;
      block(buffer_.data());
      used_ = 0;
    }
    while (len >= 64) {
      block(input);
      input += 64;
      len -= 64;
    }
    std::memcpy(buffer_.data(), input, len);
    used_ = len;
  }

  void update(std::string_view s) { update(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()); }

  [[nodiscard]] std::array<std::uint8_t, 16> finish() const {
    Md5 copy = *this;
    const std::uint64_t bit_len = copy.bytes_ * 8;
    std::uint8_t length_le[8];
    for (int i = 0; i < 8; ++i) length_le[i] = static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xFF);

    const std::size_t pad_count = copy.used_ < 56 ? 56 - copy.used_ : 120 - copy.used_;
    std::array<std::uint8_t, 64> padding{};
    padding[0] = 0x80;
    copy.update(padding.data(), pad_count);
    copy.update(length_le, 8);

    std::array<std::uint8_t, 16> digest{};
    for (int i = 0; i < 4; ++i) {
      digest[i * 4 + 0] = static_cast<std::uint8_t>(copy.state_[i] & 0xFF);
      digest[i * 4 + 1] = static_cast<std::uint8_t>((copy.state_[i] >> 8) & 0xFF);
      digest[i * 4 + 2] = static_cast<std::uint8_t>((copy.state_[i] >> 16) & 0xFF);
      digest[i * 4 + 3] = static_cast<std::uint8_t>((copy.state_[i] >> 24) & 0xFF);
    }
    return digest;
  }

private:
  void block(const std::uint8_t* in) {
    static constexpr std::uint32_t K[64] = {
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static constexpr std::uint32_t SHIFT[4][4] = {{7,12,17,22},{5,9,14,20},{4,11,16,23},{6,10,15,21}};

    std::uint32_t words[16];
    for (int i = 0; i < 16; ++i) {
      words[i] = static_cast<std::uint32_t>(in[i * 4]) |
                 (static_cast<std::uint32_t>(in[i * 4 + 1]) << 8) |
                 (static_cast<std::uint32_t>(in[i * 4 + 2]) << 16) |
                 (static_cast<std::uint32_t>(in[i * 4 + 3]) << 24);
    }

    std::uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    for (int i = 0; i < 64; ++i) {
      std::uint32_t mix;
      int index;
      switch (i / 16) {
      case 0: mix = (b & c) | (~b & d); index = i; break;
      case 1: mix = (d & b) | (~d & c); index = (5 * i + 1) % 16; break;
      case 2: mix = b ^ c ^ d; index = (3 * i + 5) % 16; break;
      default: mix = c ^ (b | ~d); index = (7 * i) % 16; break;
      }
      const std::uint32_t next = b + rotl(a + mix + K[i] + words[index], SHIFT[i / 16][i % 4]);
      a = d; d = c; c = b; b = next;
    }
    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
  }

  [[nodiscard]] static std::uint32_t rotl(std::uint32_t v, std::uint32_t n) {
    return (v << n) | (v >> (32 - n));
  }

  std::uint32_t state_[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
  std::array<std::uint8_t, 64> buffer_{};
  std::size_t used_ = 0;
  std::uint64_t bytes_ = 0;
};

// Vanilla name-derived seed: MD5 digest -> two big-endian u64 words.
[[nodiscard]] inline std::array<std::uint64_t, 2> seed_from_hash(std::string_view name) {
  Md5 digest;
  digest.update(name);
  auto bytes = digest.finish();
  std::uint64_t lo = 0, hi = 0;
  for (int i = 0; i < 8; ++i) lo = (lo << 8) | bytes[i];
  for (int i = 8; i < 16; ++i) hi = (hi << 8) | bytes[i];
  return {lo, hi};
}

// Vanilla name-derived seed from UTF-16 (malformed surrogates replaced with '?', then UTF-8), ported from seed_from_hash_utf16.
[[nodiscard]] inline std::array<std::uint64_t, 2> seed_from_hash_utf16(const std::vector<std::uint16_t>& units) {
  JavaString s(units);
  return seed_from_hash(s.to_utf8_lossy());
}

} // namespace facile::core
