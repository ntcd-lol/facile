#include "facile/core/random_hash.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::string hex(const std::array<std::uint8_t, 16>& digest) {
  const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(32);
  for (std::uint8_t b : digest) {
    out.push_back(digits[b >> 4]);
    out.push_back(digits[b & 0x0F]);
  }
  return out;
}

bool check(bool ok, const char* what) {
  if (!ok) std::cerr << "random_hash: " << what << " failed\n";
  return ok;
}

}  // namespace

int main() {
  using Seed = std::array<std::uint64_t, 2>;

  // RFC 1321 vectors from the Rust test, fed in 3-byte chunks to exercise
  // streaming through the 64-byte buffer.
  struct Vector {
    std::string_view input;
    std::string_view digest;
  };
  const Vector vectors[] = {
      {"", "d41d8cd98f00b204e9800998ecf8427e"},
      {"a", "0cc175b9c0f1b6a831c399e269772661"},
      {"abc", "900150983cd24fb0d6963f7d28e17f72"},
      {"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
      {"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
       "57edf4a22be3c955ac49da2e2107b67a"},
  };
  for (const Vector& v : vectors) {
    facile::core::Md5 md5;
    for (std::size_t i = 0; i < v.input.size(); i += 3) md5.update(v.input.substr(i, 3));
    if (!check(hex(md5.finish()) == v.digest, "RFC vector")) return 1;
  }

  const Seed ore = facile::core::seed_from_hash("minecraft:ore");
  if (!check(ore == Seed{0x9b88124de600116dULL, 0x2ae68055aa4a7761ULL}, "seed_from_hash")) return 1;

  // char::decode_utf16 replaces each malformed surrogate with '?'.
  const std::vector<std::uint16_t> malformed{0xd800, 0x61, 0xdc00};
  if (!check(facile::core::seed_from_hash_utf16(malformed) ==
                 Seed{0xa701fe58541d1f4bULL, 0xf788865b2feb105aULL},
             "seed_from_hash_utf16 malformed")) return 1;

  // A valid surrogate pair encodes U+1F600, seeded from its UTF-8 bytes F0 9F 98 80.
  const std::u16string surrogate{static_cast<char16_t>(0xd83d), static_cast<char16_t>(0xde00)};
  if (!check(facile::core::seed_from_hash_utf16(std::u16string_view(surrogate)) ==
                 Seed{0x2a02eac39d716a70ULL, 0xecf37579185927b6ULL},
             "seed_from_hash_utf16 pair")) return 1;

  facile::core::Md5 abc;
  abc.update("abc");
  if (!check(facile::core::seed_from_digest(abc.finish()) ==
                 Seed{0x900150983cd24fb0ULL, 0xd6963f7d28e17f72ULL},
             "seed_from_digest")) return 1;

  std::cout << "ok\n";
  return 0;
}
