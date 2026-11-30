#include "facile/core/position.hpp"
#include "facile/core/random.hpp"

#include <cmath>
#include <iostream>

static bool same_bits(double a, double b) {
  std::uint64_t x, y;
  static_assert(sizeof(double) == sizeof(std::uint64_t));
  std::memcpy(&x, &a, sizeof(x));
  std::memcpy(&y, &b, sizeof(y));
  return x == y;
}

int main() {
  using namespace facile::core;

  // Legacy JDK sequence and sign-extended low word (ported from horizon-core random tests).
  {
    LegacyRandom rng(0);
    if (rng.next_int() != -1155484576) { std::cerr << "seq1\n"; return 1; }
    if (rng.next_int() != -723955400) { std::cerr << "seq2\n"; return 1; }
    if (LegacyRandom(0).next_long() != static_cast<std::int64_t>(-4962768465676381896LL)) {
      std::cerr << "next_long\n"; return 1;
    }
  }

  // Reseed resets gaussian cache and stream.
  {
    LegacyRandom rng(42);
    rng.next_gaussian(); // leave cached second gaussian
    rng.set_seed(123);
    LegacyRandom fresh(123);
    for (int i = 0; i < 3; ++i) {
      double a = rng.next_gaussian();
      double b = fresh.next_gaussian();
      if (!same_bits(a, b)) { std::cerr << "gaussian reseed\n"; return 1; }
    }
  }

  // Fork produces an independent stream from next_long.
  {
    LegacyRandom rng(99);
    LegacyRandom forked = rng.fork();
    // Fork uses next_long as seed; ensure deterministic.
    auto v1 = forked.next_int();
    LegacyRandom forked2 = LegacyRandom(99).fork();
    if (v1 != forked2.next_int()) { std::cerr << "fork\n"; return 1; }
  }

  // next_int_between + triangle_float.
  {
    LegacyRandom rng(0);
    for (int i=0;i<20;++i){ int v=rng.next_int_between(5,10); if(v<5||v>=10){ std::cerr << "next_int_between\n"; return 1; } }
    LegacyRandom a(1), b(1);
    float tf = a.triangle_float(1.0f, 2.0f); (void)tf;
    (void)b;
  }

  // Positional seed and LegacyPositionalRandom parity basics (ported from Rust).
  {
    auto s = 123456789LL;
    LegacyPositionalRandom factory(s);
    BlockPos pos{10, 64, -20};
    LegacyRandom direct(position_seed(pos) ^ s);
    LegacyRandom opt = factory.at(pos);
    for (int i = 0; i < 10; ++i) {
      if (direct.next_int() != opt.next_int()) { std::cerr << "positional\n"; return 1; }
    }
    LegacyRandom h1 = factory.from_hash_of("minecraft:ore");
    LegacyRandom h2(static_cast<std::int64_t>(java_string_hash(std::string_view("minecraft:ore"))) ^ s);
    for (int i = 0; i < 10; ++i) {
      if (h1.next_int() != h2.next_int()) { std::cerr << "hash\n"; return 1; }
    }
  }

  std::cout << "ok\n";
  return 0;
}
