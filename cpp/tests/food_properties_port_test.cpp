#include "facile/world/food_properties.hpp"
#include "facile/core/random.hpp"

#include <bit>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using facile::core::LegacyRandom;
using facile::core::Vec3;
using facile::world::ConsumptionSound;
using facile::world::FoodData;
using facile::world::FoodProperties;
using facile::world::SoundCategory;

template <class T, class E>
using FoodResult = facile::world::detail::FoodResult<T, E>;
using facile::world::detail::Unit;

struct WorldError {
  std::string step;
};

// Explicitly sequenced draws: Rust's triangle_float draws left operand first.
struct TestSource {
  LegacyRandom rng{42};

  float triangle_float(float mean, float deviation) {
    const float first = rng.next_float();
    const float second = rng.next_float();
    return mean + deviation * (first - second);
  }
  float next_float() { return rng.next_float(); }
  std::uint64_t state() const { return rng.state(); }
};

struct TestWorld {
  using Error = WorldError;
  using Level = int;
  using Sound = std::string;
  using Random = std::int32_t;
  using Source = TestSource;

  Random token = 7;
  Source rng{};
  FoodData food{};
  bool player = true;
  Vec3 pos{1.0, 2.0, 3.0};
  std::string fail_step;
  std::vector<std::string> calls;
  std::vector<ConsumptionSound<Level, Sound>> sounds;

  FoodResult<Random, Error> get_random() {
    calls.push_back("get_random");
    if (fail_step == "get_random") return FoodResult<Random, Error>::failure(Error{"get_random"});
    return FoodResult<Random, Error>::success(token);
  }

  Source& random_source(Random r) {
    calls.push_back("random_source:" + std::to_string(r));
    return rng;
  }

  Vec3 position() {
    calls.push_back("position");
    return pos;
  }

  bool is_player() {
    calls.push_back("is_player");
    return player;
  }

  FoodResult<std::reference_wrapper<FoodData>, Error> food_data() {
    calls.push_back("food_data");
    if (fail_step == "food_data")
      return FoodResult<std::reference_wrapper<FoodData>, Error>::failure(Error{"food_data"});
    // The virtual player getter can switch both the stored food and the entity position.
    pos = Vec3{9.0, 8.0, 7.0};
    return FoodResult<std::reference_wrapper<FoodData>, Error>::success(std::ref(food));
  }

  FoodResult<Unit, Error> play_sound(ConsumptionSound<Level, Sound> event) {
    const std::string step = sounds.empty() ? "play_sound1" : "play_sound2";
    calls.push_back("play_sound");
    if (fail_step == step) return FoodResult<Unit, Error>::failure(Error{step});
    sounds.push_back(std::move(event));
    return FoodResult<Unit, Error>::success(Unit{});
  }
};

static int check(bool condition, const char* message) {
  if (condition) return 0;
  std::cerr << message << '\n';
  return 1;
}

int main() {
  // Rust still calls is_player() on the non-player path (`if world.is_player()`).
  const std::vector<std::string> non_player_calls{"get_random", "position", "random_source:7", "play_sound",
                                                  "is_player"};
  // A failed first sound short-circuits before is_player().
  const std::vector<std::string> consume_error_calls{"get_random", "position", "random_source:7", "play_sound"};
  const std::vector<std::string> player_calls{"get_random", "position", "random_source:7", "play_sound",
                                              "is_player", "food_data",      "position",       "random_source:7",
                                              "play_sound"};
  // LegacyRandom(42) after the two floats consumed by triangle_float(1.0, 0.4).
  constexpr std::uint64_t kStateAfterTwoFloats = 0xdfe8af71fd9ULL;

  // 1. Rust PartialEq: NaN payloads collapse, signed zeros do not.
  const FoodProperties nan_a{3, std::bit_cast<float>(0x7fc00001u), true};
  const FoodProperties nan_b{3, std::bit_cast<float>(0x7fc00002u), true};
  const FoodProperties minus_zero{3, std::bit_cast<float>(0x80000000u), true};
  const FoodProperties plus_zero{3, 0.0f, true};
  if (int rc = check(nan_a == nan_b && !(minus_zero == plus_zero) && !(nan_a == FoodProperties{4, nan_a.saturation, true}),
                     "FoodProperties equality")) return rc;

  // 2. Non-player: one sound, no hunger change, no extra draws.
  TestWorld non_player;
  non_player.player = false;
  auto np_error = FoodProperties{6, 8.0f, false}.on_consume(non_player, 11, "eat", "burp");
  if (int rc = check(!np_error && non_player.sounds.size() == 1 && non_player.calls == non_player_calls &&
                         non_player.food.food == 20 && non_player.food.saturation == 5.0f,
                     "non-player path")) return rc;

  // 3. Consumption sound fields, including the concrete triangle-float pitch.
  const auto& consume = non_player.sounds[0];
  if (int rc = check(consume.level == 11 && consume.position == Vec3{1.0, 2.0, 3.0} && consume.sound == "eat" &&
                         consume.category == SoundCategory::Neutral && consume.volume == 1.0f &&
                         std::bit_cast<std::uint32_t>(consume.pitch) == 0x3fa273d1u,
                     "consume sound")) return rc;

  // 4. Player: hunger clamped to 14 and saturation to that new food value.
  TestWorld player;
  auto p_error = FoodProperties{-6, 8.0f, true}.on_consume(player, 11, "eat", "burp");
  if (int rc = check(!p_error && player.food.food == 14 && player.food.saturation == 13.0f &&
                         player.calls == player_calls,
                     "player path")) return rc;

  // 5. Burp sound uses the category Players, volume 0.5, re-read position and a fresh draw.
  const auto& burp = player.sounds[1];
  if (int rc = check(burp.level == 11 && burp.position == Vec3{9.0, 8.0, 7.0} && burp.sound == "burp" &&
                         burp.category == SoundCategory::Players && burp.volume == 0.5f &&
                         std::bit_cast<std::uint32_t>(burp.pitch) == 0x3f77e3f9u,
                     "burp sound")) return rc;

  // 6. get_random failure stops before any other hook.
  TestWorld no_random;
  no_random.fail_step = "get_random";
  auto e1 = FoodProperties{1, 1.0f, true}.on_consume(no_random, 11, "eat", "burp");
  if (int rc = check(e1 && e1->step == "get_random" && no_random.calls == std::vector<std::string>{"get_random"} &&
                         no_random.sounds.empty(),
                     "get_random error")) return rc;

  // 7. First sound failure skips is_player and food_data; no third draw.
  TestWorld no_consume;
  no_consume.fail_step = "play_sound1";
  auto e2 = FoodProperties{-6, 8.0f, true}.on_consume(no_consume, 11, "eat", "burp");
  if (int rc = check(e2 && e2->step == "play_sound1" && no_consume.food.food == 20 &&
                         no_consume.calls == consume_error_calls && no_consume.rng.state() == kStateAfterTwoFloats,
                     "consume sound error")) return rc;

  // 8. food_data failure leaves earlier writes intact but skips the burp and its draw.
  TestWorld no_food;
  no_food.fail_step = "food_data";
  auto e3 = FoodProperties{-6, 8.0f, true}.on_consume(no_food, 11, "eat", "burp");
  if (int rc = check(e3 && e3->step == "food_data" && no_food.sounds.size() == 1 && no_food.food.food == 20 &&
                         no_food.rng.state() == kStateAfterTwoFloats,
                     "food_data error")) return rc;

  // 9. Burp failure is reported after the hunger write has already happened.
  TestWorld no_burp;
  no_burp.fail_step = "play_sound2";
  auto e4 = FoodProperties{-6, 8.0f, true}.on_consume(no_burp, 11, "eat", "burp");
  if (int rc = check(e4 && e4->step == "play_sound2" && no_burp.food.food == 14 && no_burp.sounds.size() == 1 &&
                         no_burp.calls == player_calls,
                     "burp sound error")) return rc;

  std::cout << "ok\n";
  return 0;
}
