#include "facile/core/md5.hpp"

#include <array>
#include <iostream>
#include <string>

static std::string hex(const std::array<std::uint8_t,16>& d) {
  const char* h = "0123456789abcdef";
  std::string s; s.reserve(32);
  for (auto b : d) { s.push_back(h[b >> 4]); s.push_back(h[b & 15]); }
  return s;
}

int main() {
  struct { const char* input; const char* expected; } cases[] = {
    {"", "d41d8cd98f00b204e9800998ecf8427e"},
    {"a", "0cc175b9c0f1b6a831c399e269772661"},
    {"abc", "900150983cd24fb0d6963f7d28e17f72"},
    {"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
    {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
    {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", "d174ab98d277d9f5a5611c2c9f419d9f"},
    {"12345678901234567890123456789012345678901234567890123456789012345678901234567890", "57edf4a22be3c955ac49da2e2107b67a"},
  };
  for (const auto& c : cases) {
    facile::core::Md5 md5;
    std::string s(c.input);
    // streaming in 3-byte chunks like Rust tests
    for (std::size_t i = 0; i < s.size(); i += 3) {
      md5.update(std::string_view(s).substr(i, 3));
    }
    auto actual = hex(md5.finish());
    if (actual != c.expected) {
      std::cerr << "md5 mismatch for [" << c.input << "]: " << actual << " != " << c.expected << "\n";
      return 1;
    }
  }
  auto seed = facile::core::seed_from_hash("minecraft:ore");
  if (seed[0] == 0 && seed[1] == 0) return 1;
  // seed_from_hash_utf16 malformed surrogate replacement (ported Rust test).
  auto s1 = facile::core::seed_from_hash_utf16(std::vector<std::uint16_t>{0xd800, 0x61, 0xdc00});
  auto s2 = facile::core::seed_from_hash("?a?");
  if (s1 != s2) { std::cerr << "utf16 malformed\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
