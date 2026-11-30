#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <type_traits>
#include <utility>

#include "facile/core/random_owner.hpp"

namespace fc = facile::core;

static_assert(!std::is_convertible_v<fc::EntityRandom, fc::LevelRandom>);
static_assert(!std::is_convertible_v<fc::LevelRandom, fc::EntityRandom>);
static_assert(!std::is_convertible_v<fc::EntityPositional, fc::LevelPositional>);
static_assert(fc::OwnerRandomSource<fc::EntityRandom>);
static_assert(fc::OwnerRandomSource<fc::LevelRandom>);
static_assert(std::is_same_v<decltype(std::declval<fc::EntityRandom&>().fork()), fc::EntityRandom>);
static_assert(std::is_same_v<decltype(std::declval<fc::LevelRandom&>().fork()), fc::LevelRandom>);
static_assert(std::is_copy_constructible_v<fc::EntityRandom>);
static_assert(std::is_copy_constructible_v<fc::LevelPositional>);

namespace {

bool near(double a, double b, double epsilon = 1e-12) {
  return std::abs(a - b) <= epsilon * std::max(1.0, std::abs(b));
}

std::array<double, 5> draws(fc::OwnerRandomSource auto& random) {
  return {static_cast<double>(random.next_int_bound(7)), static_cast<double>(random.next_long()),
          static_cast<double>(random.next_float()), random.next_double(), random.next_gaussian()};
}

bool expected_draws(const std::array<double, 5>& values) {
  return values[0] == 1.0 && values[1] == 1008396158678580224.0 &&
         values[2] == 0.047939300537109375 && near(values[3], 0.30871945533265976, 1e-15) &&
         near(values[4], -1.2314225495957323);
}

} // namespace

int main() {
  int failures = 0;
  const auto check = [&failures](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << '\n';
      ++failures;
    }
  };

  fc::EntityRandom entity = fc::EntityRandom::own(fc::LegacyRandom(42));
  const auto entity_draws = draws(entity);
  check(expected_draws(entity_draws), "entity owner draw sequence from Rust seed 42");

  fc::LevelRandom level = fc::LevelRandom::for_level(fc::LegacyRandom(42));
  check(expected_draws(draws(level)), "level owner draw sequence from Rust seed 42");

  const std::uint64_t state_after_draws = entity.state();
  const double cached_gaussian = entity.next_gaussian();
  check(state_after_draws == 0x17610c9AC841ULL && near(cached_gaussian, 0.9144954758720792),
        "state and cached second gaussian after Rust draws");

  fc::LevelRandom fork_parent = fc::LevelRandom::for_level(fc::LegacyRandom(42));
  fc::LevelRandom fork_child = fork_parent.fork();
  check(fork_child.state() == 0x9D30D3126C9AULL && fork_parent.state() == 0xDFE8AF71FD9ULL,
        "typed fork consumes one long and reseeds the child");

  fc::EntityRandom positional_parent = fc::EntityRandom::own(fc::LegacyRandom(42));
  fc::EntityPositional positional = positional_parent.fork_positional();
  check(positional.seed() == -5025562857975149833LL && positional_parent.state() == 0xDFE8AF71FD9ULL,
        "fork_positional consumes one long from the owner");

  const int from_hash = positional.from_hash_of("minecraft:ore").next_int();
  const int at_position = positional.at(fc::BlockPos{10, 64, -20}).next_int();
  check(from_hash == -876586675 && at_position == 1544447658,
        "typed positional factories return vanilla-seeded sources");

  check(positional.from_seed(99).next_int() == -1192035722,
        "from_seed ignores the factory base, as in Rust");

  fc::EntityRandom reseeded = fc::EntityRandom::own(fc::LegacyRandom(1));
  reseeded.set_seed(7);
  const double gaussian_a = reseeded.next_gaussian();
  const double gaussian_b = reseeded.next_gaussian();
  check(near(gaussian_a, 0.8452060657049847) && near(gaussian_b, 0.9128761787534405),
        "set_seed resets the gaussian cache");

  fc::EntityRandom bounded_a = fc::EntityRandom::own(fc::LegacyRandom(1234));
  const int inclusive = bounded_a.next_int_between_inclusive(3, 9);
  const std::uint64_t inclusive_state = bounded_a.state();
  fc::EntityRandom bounded_b = fc::EntityRandom::own(fc::LegacyRandom(-5));
  const int between = bounded_b.next_int_between(10, 20);
  const std::uint64_t between_state = bounded_b.state();
  fc::EntityRandom triangle_src = fc::EntityRandom::own(fc::LegacyRandom(42));
  const double triangle_value = triangle_src.triangle(0.0, 1.0);
  check(inclusive == 4 && inclusive_state == 0xA58668A8255EULL && between == 11 &&
            between_state == 0x44F0E866A8E9ULL && near(triangle_value, 0.04434020827302265),
        "bounded draws and triangle keep Rust arithmetic and draw order");

  fc::EntityRandom invalid = fc::EntityRandom::own(fc::LegacyRandom(42));
  bool threw = false;
  try {
    invalid.next_int_bound(0);
  } catch (const fc::InvalidBound&) {
    threw = true;
  }
  const std::uint64_t after_zero = invalid.state();
  bool threw_negative = false;
  try {
    invalid.next_int_bound(-1);
  } catch (const fc::InvalidBound&) {
    threw_negative = true;
  }
  check(threw && threw_negative && after_zero == 0x5DEECE647ULL && invalid.state() == after_zero,
        "invalid bounds throw before consuming state");

  if (failures != 0) return 1;
  std::cout << "ok\n";
  return 0;
}
