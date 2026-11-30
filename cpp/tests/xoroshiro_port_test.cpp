#include "facile/core/xoroshiro.hpp"

#include <iostream>

int main() {
  using namespace facile::core;
  // Construction + determinism.
  XoroshiroRandom a(0);
  XoroshiroRandom b(0);
  for (int i = 0; i < 10; ++i) {
    if (a.next_long() != b.next_long()) { std::cerr << "determinism\n"; return 1; }
  }
  // bound=1 always 0.
  XoroshiroRandom c(123);
  for (int i = 0; i < 10; ++i) if (c.next_int_bound(1) != 0) { std::cerr << "bound1\n"; return 1; }
  // from_state zero falls back to golden/silver.
  auto z = XoroshiroRandom::from_state(0,0);
  if (z.lo() != XoroshiroRandom::kGoldenRatio || z.hi() != XoroshiroRandom::kSilverRatio) {
    std::cerr << "from_state zero\n"; return 1;
  }
  // fork advances source and yields deterministic forked stream.
  XoroshiroRandom d(42);
  XoroshiroRandom d_ref(42);
  auto forked = d.fork();
  auto forked_ref = d_ref.fork();
  if (forked.next_long() != forked_ref.next_long()) { std::cerr << "fork\n"; return 1; }
  // fork_positional (ported Rust RandomSource::fork_positional).
  XoroshiroRandom fp(42), fp_ref(42);
  auto pos_a = fp.fork_positional();
  auto pos_b = fp_ref.fork_positional();
  if (pos_a.at(BlockPos{0,0,0}).next_long() != pos_b.at(BlockPos{0,0,0}).next_long()) { std::cerr << "fork_positional\n"; return 1; }
  // Positional + hash-derived.
  XoroshiroPositionalRandom pos(0,0);
  auto p1 = pos.at(BlockPos{0,0,0});
  auto p2 = pos.at(BlockPos{0,0,0});
  if (p1.next_long() != p2.next_long()) { std::cerr << "positional\n"; return 1; }
  auto h1 = pos.from_hash_of("minecraft:ore");
  auto h2 = pos.from_hash_of("minecraft:ore");
  if (h1.next_long() != h2.next_long()) { std::cerr << "hash\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
