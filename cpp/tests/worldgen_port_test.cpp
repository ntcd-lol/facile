#include "facile/core/worldgen.hpp"

#include <iostream>

int main() {
  using namespace facile::core;
  // Wrapped LegacyRandom worldgen adapter.
  WorldgenRandom<LegacyRandom> rng(LegacyRandom(0));
  auto first = rng.next_bits(31);
  auto first_again = WorldgenRandom<LegacyRandom>(LegacyRandom(0)).next_bits(31);
  if (first != first_again) { std::cerr << "next_bits determinism\n"; return 1; }
  if (rng.count() != 1) { std::cerr << "count\n"; return 1; }

  // Seed helpers (ported).
  WorldgenRandom<LegacyRandom> a(LegacyRandom(0)), b(LegacyRandom(0));
  if (a.set_decoration_seed(99, 1, 2) != b.set_decoration_seed(99, 1, 2)) { std::cerr << "decoration\n"; return 1; }
  WorldgenRandom<LegacyRandom> c(LegacyRandom(0)), d(LegacyRandom(0));
  c.set_feature_seed(5, 3, 4); d.set_feature_seed(5, 3, 4);
  if (c.next_int() != d.next_int()) { std::cerr << "feature\n"; return 1; }
  WorldgenRandom<LegacyRandom> e(LegacyRandom(0)), f(LegacyRandom(0));
  e.set_large_feature_seed(5, 1, 2); f.set_large_feature_seed(5, 1, 2);
  if (e.next_int() != f.next_int()) { std::cerr << "large\n"; return 1; }
  WorldgenRandom<LegacyRandom> g(LegacyRandom(0)), h(LegacyRandom(0));
  g.set_large_feature_with_salt(5, 1, 2, 3); h.set_large_feature_with_salt(5, 1, 2, 3);
  if (g.next_int() != h.next_int()) { std::cerr << "salt\n"; return 1; }

  // WorldgenPositional fork + plain sources.
  {
    WorldgenRandom<LegacyRandom> wp(LegacyRandom(0));
    auto pos = wp.fork_positional();
    auto r1 = pos.at(BlockPos{0,0,0});
    auto r2 = pos.at(BlockPos{0,0,0});
    if (r1.next_int() != r2.next_int()) { std::cerr << "worldgen positional\n"; return 1; }
    if (r1.wrapped()) { std::cerr << "should be plain\n"; return 1; }
  }

  // slime chunk random deterministic.
  auto s1 = slime_chunk_random(0, 0, 1234, 98758734);
  auto s2 = slime_chunk_random(0, 0, 1234, 98758734);
  if (s1.next_int() != s2.next_int()) { std::cerr << "slime\n"; return 1; }

  // Xoroshiro worldgen source.
  WorldgenRandom<XoroshiroRandom> xo(XoroshiroRandom(0));
  auto xv1 = xo.next_bits(32);
  auto xv2 = WorldgenRandom<XoroshiroRandom>(XoroshiroRandom(0)).next_bits(32);
  if (xv1 != xv2) { std::cerr << "xoroshiro worldgen\n"; return 1; }

  std::cout << "ok\n";
  return 0;
}
