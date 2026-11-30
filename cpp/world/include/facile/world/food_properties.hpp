#pragma once

#include <bit>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

#include "facile/core/vec3.hpp"

namespace facile::world {

namespace detail {

// Rust unit value, for methods whose Result payload is `()`.
struct Unit {};

// Rust Result<T, E> shape used by the world hooks. Non-owning: value/error are
// optional, so a failure leaves no value and a success leaves no error.
template <class T, class E>
struct FoodResult {
  std::optional<T> value;
  std::optional<E> error;

  static FoodResult success(T v) {
    FoodResult r;
    r.value.emplace(std::move(v));
    return r;
  }
  static FoodResult failure(E e) {
    FoodResult r;
    r.error.emplace(std::move(e));
    return r;
  }
  [[nodiscard]] bool ok() const { return value.has_value(); }
  [[nodiscard]] bool is_err() const { return error.has_value(); }
  [[nodiscard]] T& operator*() { return *value; }
  [[nodiscard]] const T& operator*() const { return *value; }
};

// Rust food.rs min/max/clamp: NaN propagates and signed zeros are kept by bits.
[[nodiscard]] inline float food_min(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f)
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b));
  return a < b ? a : b;
}

[[nodiscard]] inline float food_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f)
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b));
  return a > b ? a : b;
}

[[nodiscard]] inline float food_clamp(float v, float lo, float hi) {
  return v < lo ? lo : food_min(v, hi);
}

} // namespace detail

// Dependency from horizon-world food.rs: the eating path FoodData::eat_properties.
struct FoodData {
  std::int32_t food = 20;
  float saturation = 5.0f;
  float exhaustion = 0.0f;
  std::int32_t timer = 0;

  void eat(std::int32_t nutrition, float saturation_modifier) {
    eat_properties(nutrition, static_cast<float>(nutrition) * saturation_modifier * 2.0f);
  }

  void eat_properties(std::int32_t nutrition, float added_saturation) {
    // Rust wrapping_add on i32; C++ signed overflow would be undefined.
    const auto sum = static_cast<std::uint32_t>(nutrition) + static_cast<std::uint32_t>(food);
    const auto total = static_cast<std::int32_t>(sum);
    food = total < 0 ? 0 : (total > 20 ? 20 : total);
    saturation = detail::food_clamp(added_saturation + saturation, 0.0f, static_cast<float>(food));
  }
};

enum class SoundCategory { Neutral, Players };

template <class L, class S>
struct ConsumptionSound {
  L level;
  facile::core::Vec3 position;
  S sound;
  SoundCategory category;
  float volume;
  float pitch;
};

// Rust FoodConsumptionWorld as a C++20 concept; Error is returned as
// std::optional<Error> (empty == Ok), the repo's existing Result shape.
template <class W>
concept FoodConsumptionWorld =
    requires(W& world, typename W::Level level, typename W::Sound sound, typename W::Random random,
             ConsumptionSound<typename W::Level, typename W::Sound> event) {
      typename W::Error;
      typename W::Level;
      typename W::Sound;
      typename W::Random;
      typename W::Source;
      { world.get_random() } -> std::same_as<detail::FoodResult<typename W::Random, typename W::Error>>;
      { world.random_source(random) } -> std::same_as<typename W::Source&>;
      { world.position() } -> std::same_as<facile::core::Vec3>;
      { world.is_player() } -> std::same_as<bool>;
      { world.food_data() } -> std::same_as<detail::FoodResult<std::reference_wrapper<FoodData>, typename W::Error>>;
      { world.play_sound(event) } -> std::same_as<detail::FoodResult<detail::Unit, typename W::Error>>;
      { world.random_source(random).triangle_float(1.0f, 0.4f) } -> std::same_as<float>;
      { world.random_source(random).next_float() } -> std::same_as<float>;
      requires std::copy_constructible<typename W::Level>;
      requires std::copy_constructible<typename W::Sound>;
      requires std::copy_constructible<typename W::Random>;
    };

struct FoodProperties {
  std::int32_t nutrition = 0;
  float saturation = 0.0f;
  bool can_always_eat = false;

  // Rust PartialEq: every NaN equals every NaN, otherwise compare f32 bits
  // (so +0.0 and -0.0 are distinct).
  [[nodiscard]] bool operator==(const FoodProperties& other) const {
    if (nutrition != other.nutrition || can_always_eat != other.can_always_eat) return false;
    if (std::isnan(saturation) || std::isnan(other.saturation))
      return std::isnan(saturation) && std::isnan(other.saturation);
    return std::bit_cast<std::uint32_t>(saturation) == std::bit_cast<std::uint32_t>(other.saturation);
  }

  // Port of on_consume: consumption sound, hunger and burp, in Rust's order.
  template <FoodConsumptionWorld W>
  [[nodiscard]] std::optional<typename W::Error> on_consume(W& world, typename W::Level level,
                                                            typename W::Sound consume_sound,
                                                            typename W::Sound burp_sound) const {
    auto random_result = world.get_random();
    if (!random_result.ok()) return std::move(random_result.error);
    // Random: Copy in Rust; both draws use the same copied handle.
    const auto random = *random_result;
    const facile::core::Vec3 first_position = world.position();
    const float pitch = world.random_source(random).triangle_float(1.0f, 0.4f);
    auto consume = world.play_sound(ConsumptionSound<typename W::Level, typename W::Sound>{
        level, first_position, std::move(consume_sound), SoundCategory::Neutral, 1.0f, pitch});
    if (!consume.ok()) return std::move(consume.error);

    if (world.is_player()) {
      auto data = world.food_data();
      if (!data.ok()) return std::move(data.error);
      (*data).get().eat_properties(nutrition, saturation);
      // Entity coordinates are read again after the virtual player's food getter.
      const facile::core::Vec3 burp_position = world.position();
      const float burp_pitch = 0.9f + world.random_source(random).next_float() * (1.0f - 0.9f);
      auto burp = world.play_sound(ConsumptionSound<typename W::Level, typename W::Sound>{
          level, burp_position, std::move(burp_sound), SoundCategory::Players, 0.5f, burp_pitch});
      if (!burp.ok()) return std::move(burp.error);
    }
    return std::nullopt;
  }
};

} // namespace facile::world
