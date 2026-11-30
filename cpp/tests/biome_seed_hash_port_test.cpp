#include "facile/core/biome_seed_hash.hpp"

#include <cstdint>
#include <iostream>

int main() {
  using facile::core::hash;

  // Expected values computed from the Rust seed_hash.rs algorithm, including
  // its K[26] = 0xb00327c7; these are not plain SHA-256 digests.
  struct Case {
    std::int64_t seed;
    std::int64_t expected;
  };
  constexpr Case cases[] = {
      {0, INT64_C(-8579673517314565241)},
      {1, INT64_C(-8151828134280356953)},
      {-1, INT64_C(-4652364355689920671)},
      {42, INT64_C(3564479504062371699)},
      {INT64_MIN, INT64_C(4121557169782070939)},
      {INT64_MAX, INT64_C(-4902266122593613229)},
      {INT64_C(81985529216486895), INT64_C(-4695523579003840826)},
      {-INT64_C(81985529216486895), INT64_C(6082642682789713816)},
  };
  for (const Case& c : cases) {
    if (hash(c.seed) != c.expected) {
      std::cerr << "hash(" << c.seed << ") mismatch\n";
      return 1;
    }
  }

  // biome.rs::obfuscate_seed forwards to the same transform.
  if (facile::core::obfuscate_seed(INT64_C(81985529216486895)) != INT64_C(-4695523579003840826)) {
    std::cerr << "obfuscate_seed mismatch\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
