#include "facile/renderer/end_sky.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Sha256 {
  std::uint32_t state[8];
  std::uint64_t bitcount;
  std::uint8_t buffer[64];
  std::uint32_t buflen;

  static constexpr std::uint32_t k[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u,
  };

  static std::uint32_t rotr(std::uint32_t x, std::uint32_t n) { return (x >> n) | (x << (32u - n)); }
  static std::uint32_t ch(std::uint32_t x, std::uint32_t y, std::uint32_t z) { return (x & y) ^ (~x & z); }
  static std::uint32_t maj(std::uint32_t x, std::uint32_t y, std::uint32_t z) { return (x & y) ^ (x & z) ^ (y & z); }
  static std::uint32_t ep0(std::uint32_t x) { return rotr(x, 2) ^ rotr(x, 13) ^ rotr(x, 22); }
  static std::uint32_t ep1(std::uint32_t x) { return rotr(x, 6) ^ rotr(x, 11) ^ rotr(x, 25); }
  static std::uint32_t sig0(std::uint32_t x) { return rotr(x, 7) ^ rotr(x, 18) ^ (x >> 3); }
  static std::uint32_t sig1(std::uint32_t x) { return rotr(x, 17) ^ rotr(x, 19) ^ (x >> 10); }

  Sha256() { init(); }

  void init() {
    state[0] = 0x6a09e667u; state[1] = 0xbb67ae85u; state[2] = 0x3c6ef372u; state[3] = 0xa54ff53au;
    state[4] = 0x510e527fu; state[5] = 0x9b05688cu; state[6] = 0x1f83d9abu; state[7] = 0x5be0cd19u;
    bitcount = 0;
    buflen = 0;
  }

  void transform(const std::uint8_t data[64]) {
    std::uint32_t m[64];
    for (int i = 0; i < 16; ++i) {
      m[i] = (static_cast<std::uint32_t>(data[i * 4]) << 24) |
             (static_cast<std::uint32_t>(data[i * 4 + 1]) << 16) |
             (static_cast<std::uint32_t>(data[i * 4 + 2]) << 8) |
             static_cast<std::uint32_t>(data[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      m[i] = sig1(m[i - 2]) + m[i - 7] + sig0(m[i - 15]) + m[i - 16];
    }
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
      const std::uint32_t t1 = h + ep1(e) + ch(e, f, g) + k[i] + m[i];
      const std::uint32_t t2 = ep0(a) + maj(a, b, c);
      h = g; g = f; f = e; e = d + t1;
      d = c; c = b; b = a; a = t1 + t2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
  }

  void update(const std::uint8_t* data, std::size_t len) {
    for (std::size_t i = 0; i < len; ++i) {
      buffer[buflen++] = data[i];
      if (buflen == 64) {
        transform(buffer);
        bitcount += 512;
        buflen = 0;
      }
    }
  }

  std::array<std::uint8_t, 32> finish() {
    std::uint32_t i = buflen;
    if (buflen < 56) {
      buffer[i++] = 0x80;
      while (i < 56) buffer[i++] = 0;
    } else {
      buffer[i++] = 0x80;
      while (i < 64) buffer[i++] = 0;
      transform(buffer);
      std::memset(buffer, 0, 56);
    }
    bitcount += buflen * 8ULL;
    buffer[63] = static_cast<std::uint8_t>(bitcount);
    buffer[62] = static_cast<std::uint8_t>(bitcount >> 8);
    buffer[61] = static_cast<std::uint8_t>(bitcount >> 16);
    buffer[60] = static_cast<std::uint8_t>(bitcount >> 24);
    buffer[59] = static_cast<std::uint8_t>(bitcount >> 32);
    buffer[58] = static_cast<std::uint8_t>(bitcount >> 40);
    buffer[57] = static_cast<std::uint8_t>(bitcount >> 48);
    buffer[56] = static_cast<std::uint8_t>(bitcount >> 56);
    transform(buffer);
    std::array<std::uint8_t, 32> hash{};
    for (int j = 0; j < 8; ++j) {
      hash[j * 4] = static_cast<std::uint8_t>(state[j] >> 24);
      hash[j * 4 + 1] = static_cast<std::uint8_t>(state[j] >> 16);
      hash[j * 4 + 2] = static_cast<std::uint8_t>(state[j] >> 8);
      hash[j * 4 + 3] = static_cast<std::uint8_t>(state[j]);
    }
    return hash;
  }
};

std::string hex(const std::array<std::uint8_t, 32>& hash) {
  std::ostringstream oss;
  oss << std::hex << std::setfill('0');
  for (auto b : hash) oss << std::setw(2) << static_cast<unsigned>(b);
  return oss.str();
}

std::string digest_vertices(std::vector<facile::renderer::SkyVertex> mesh) {
  for (auto& v : mesh) {
    for (float& x : v.pos) {
      const float n = std::round(x * 1024.0F) / 1024.0F;
      x = (n == 0.0F) ? 0.0F : n;
    }
  }
  Sha256 sha;
  sha.update(reinterpret_cast<const std::uint8_t*>(mesh.data()), mesh.size() * sizeof(facile::renderer::SkyVertex));
  return hex(sha.finish());
}

} // namespace

int main() {
  using facile::renderer::end_sky::kVertices;
  using facile::renderer::end_sky::vertices;

  // Captured from game/end.rs at 34c3c1cf for full, tiled and non-binary UVs.
  // Quantize positions only, avoiding platform sin/cos rounding differences;
  // quad order, UVs, tint, material and light retain their exact byte values.
  const struct {
    std::array<float, 4> uv;
    const char* expected;
  } cases[] = {
      {{0.0F, 0.0F, 1.0F, 1.0F}, "82a9be3f3ed1f733017df2c81dc6dff163f67bf739c768e3fd0f90f00c7802f6"},
      {{0.125F, 0.25F, 0.375F, 0.5F},
       "05a058bd8e70cff900c8e1c81061892ed27866d86498ebe1e8ae5af4c3b770ef"},
      {{0.13F, 0.27F, 0.41F, 0.59F},
       "93064b9fd2e745da46b927b2625edc8a381bb8c6e20b0f0880e816c4c1745ec1"},
  };

  for (const auto& tc : cases) {
    auto mesh = vertices(tc.uv);
    if (mesh.size() != kVertices) {
      std::cerr << "unexpected vertex count: " << mesh.size() << " expected " << kVertices << '\n';
      return 1;
    }
    const std::string hash = digest_vertices(std::move(mesh));
    if (hash != tc.expected) {
      std::cerr << "end sky hash mismatch for uv [" << tc.uv[0] << ',' << tc.uv[1] << ',' << tc.uv[2]
                << ',' << tc.uv[3] << "]: expected " << tc.expected << " got " << hash << '\n';
      return 2;
    }
  }

  // Basic structural properties.
  const auto mesh = vertices({0.0F, 0.0F, 1.0F, 1.0F});
  for (const auto& v : mesh) {
    if (v.layer != 2 || v.color != 0xFF282828u || v.light != 0) {
      std::cerr << "unexpected end sky vertex attributes\n";
      return 3;
    }
    if (v.normal[0] != 0 || v.normal[1] != 0 || v.normal[2] != 0 || v.normal[3] != 0) {
      std::cerr << "unexpected end sky normal\n";
      return 4;
    }
  }

  std::cout << "ok cases=" << (sizeof(cases) / sizeof(cases[0])) << " vertices=" << mesh.size() << '\n';
  return 0;
}
