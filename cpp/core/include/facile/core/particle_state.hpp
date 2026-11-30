#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "facile/core/random.hpp"

namespace facile::core::particle_state {

enum class ParticleSizeCurve : std::uint8_t {
  Fixed,
  GrowIn,
  Flame,
  Lava,
  Portal,
  ReversePortal,
  Shriek,
  Flash,
};

[[nodiscard]] inline float mod_curve(std::array<float, 2> range, std::int32_t age, std::int32_t lifetime) {
  const float denom = static_cast<float>(std::max(1, lifetime));
  const float progress = std::clamp(static_cast<float>(age) / denom, 0.0f, 1.0f);
  return range[0] + (range[1] - range[0]) * progress;
}

/// `Particle.LifetimeAlpha.currentAlphaForAge`.
[[nodiscard]] inline float lifetime_alpha(std::array<float, 4> a, std::int32_t age, std::int32_t lifetime,
                                          float partial) {
  const float t = ((static_cast<float>(age) + partial) / static_cast<float>(lifetime) - a[2]) / (a[3] - a[2]);
  if (std::abs(a[0] - a[1]) < 1.0e-5f) {
    return a[0];
  }
  return a[0] + (a[1] - a[0]) * std::clamp(t, 0.0f, 1.0f);
}

/// `FireflyParticle.getLifetimeProgress`.
[[nodiscard]] inline float lifetime_progress(std::int32_t age, std::int32_t lifetime, float partial) {
  return std::clamp((static_cast<float>(age) + partial) / static_cast<float>(lifetime), 0.0f, 1.0f);
}

/// `FireflyParticle.getFadeAmount`.
[[nodiscard]] inline float fade_amount(float progress, float fade_in, float fade_out) {
  if (progress >= 1.0f - fade_in) {
    return (1.0f - progress) / fade_in;
  }
  if (progress <= fade_out) {
    return progress / fade_out;
  }
  return 1.0f;
}

[[nodiscard]] inline float quad_size(ParticleSizeCurve curve, float base_size, std::int32_t age, std::int32_t lifetime,
                                     float partial) {
  const float t = (static_cast<float>(age) + partial) / static_cast<float>(lifetime);
  switch (curve) {
    case ParticleSizeCurve::Fixed:
      return base_size;
    case ParticleSizeCurve::GrowIn:
      return base_size * std::clamp(t * 32.0f, 0.0f, 1.0f);
    case ParticleSizeCurve::Flame:
      return base_size * (1.0f - t * t * 0.5f);
    case ParticleSizeCurve::Lava:
      return base_size * (1.0f - t * t);
    case ParticleSizeCurve::Portal: {
      const float s = 1.0f - t;
      return base_size * (1.0f - s * s);
    }
    case ParticleSizeCurve::ReversePortal:
      return base_size * (1.0f - (static_cast<float>(age) + partial) / (static_cast<float>(lifetime) * 1.5f));
    case ParticleSizeCurve::Shriek:
      return base_size * std::clamp(t * 0.75f, 0.0f, 1.0f);
    case ParticleSizeCurve::Flash:
      return 7.1f * static_cast<float>(std::sin(static_cast<double>((static_cast<float>(age) + partial - 1.0f) * 0.25f *
                                                                     static_cast<float>(std::numbers::pi))));
  }
  return base_size;
}

/// `Mth.nextDouble(random, min, max)`.
[[nodiscard]] inline double next_double_between(LegacyRandom& random, double min, double max) {
  if (min >= max) {
    return min;
  }
  return random.next_double() * (max - min) + min;
}

/// `NoxiousGasCloudParticle.pickRandomParticleSpawnPoint`.
[[nodiscard]] inline std::array<double, 3> pick_random_particle_spawn_point(LegacyRandom& random,
                                                                             std::array<std::int32_t, 3> center_block) {
  const double dx = static_cast<double>(random.next_float() - 0.5f);
  const double dz = static_cast<double>(random.next_float() - 0.5f);
  const double length = std::sqrt(dx * dx + dz * dz);
  double nx = 0.0;
  double nz = 0.0;
  if (length >= static_cast<double>(1.0e-5f)) {
    nx = dx / length;
    nz = dz / length;
  }
  const double distance = static_cast<double>(random.next_float() * 3.0f);
  return {
      static_cast<double>(center_block[0]) + 0.5 + nx * distance,
      static_cast<double>(center_block[1]) + 0.5 - 0.25,
      static_cast<double>(center_block[2]) + 0.5 + nz * distance,
  };
}

/// ClientLevel.addBreakingParticles placement, using local outline boxes.
[[nodiscard]] inline std::optional<std::array<double, 3>> breaking_position(
    LegacyRandom& random, std::array<std::int32_t, 3> pos, std::array<std::int32_t, 3> face,
    std::span<const std::array<double, 6>> boxes) {
  if (boxes.empty()) {
    return std::nullopt;
  }
  std::array<double, 6> bounds = boxes.front();
  for (const auto& b : boxes.subspan(1)) {
    for (int i = 0; i < 3; ++i) {
      bounds[i] = std::min(bounds[i], b[i]);
      bounds[i + 3] = std::max(bounds[i + 3], b[i + 3]);
    }
  }
  std::array<double, 3> p{};
  for (int i = 0; i < 3; ++i) {
    p[i] = static_cast<double>(pos[i]) + random.next_double() * (bounds[i + 3] - bounds[i] - static_cast<double>(0.2f)) +
           static_cast<double>(0.1f) + bounds[i];
  }
  for (int i = 0; i < 3; ++i) {
    if (face[i] == -1) {
      p[i] = static_cast<double>(pos[i]) + bounds[i] - static_cast<double>(0.1f);
    } else if (face[i] == 1) {
      p[i] = static_cast<double>(pos[i]) + bounds[i + 3] + static_cast<double>(0.1f);
    }
  }
  return p;
}

/// ClientLevel.addDestroyBlockEffect placement and pre-constructor velocities.
inline void destroy_positions(std::array<std::int32_t, 3> pos, std::span<const std::array<double, 6>> boxes,
                              const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  for (const auto& b : boxes) {
    std::array<double, 3> widths{};
    std::array<std::size_t, 3> counts{};
    for (int i = 0; i < 3; ++i) {
      widths[i] = std::min(b[i + 3] - b[i], 1.0);
      counts[i] = std::max<std::size_t>(2, static_cast<std::size_t>(std::ceil(widths[i] / 0.25)));
    }
    for (std::size_t x = 0; x < counts[0]; ++x) {
      for (std::size_t y = 0; y < counts[1]; ++y) {
        for (std::size_t z = 0; z < counts[2]; ++z) {
          const std::array<std::size_t, 3> cells{x, y, z};
          std::array<double, 3> relative{};
          std::array<double, 3> p_out{};
          std::array<double, 3> v_out{};
          for (int i = 0; i < 3; ++i) {
            relative[i] = (static_cast<double>(cells[i]) + 0.5) / static_cast<double>(counts[i]);
            p_out[i] = static_cast<double>(pos[i]) + (relative[i] * widths[i] + b[i]);
            v_out[i] = relative[i] - 0.5;
          }
          emit(p_out, v_out);
        }
      }
    }
  }
}

struct Burst {
  std::uint32_t count = 0;
  std::optional<double> speed;
  double y = 0.0;

  static constexpr Burst villager() { return {5, 0.02, 1.0}; }
  static constexpr Burst taming() { return {7, 0.02, 0.5}; }
  static constexpr Burst allay() { return {3, 0.02, 0.5}; }
  static constexpr Burst dolphin() { return {7, 0.01, 0.2}; }
  static constexpr Burst horse_eating() { return {1, std::nullopt, 0.5}; }
};

/// Particles about an entity's box, as `AbstractVillager.addParticlesAroundSelf` and related events.
inline void around_self(LegacyRandom& random, std::array<double, 3> feet, double width, double height, Burst burst,
                        const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  for (std::uint32_t i = 0; i < burst.count; ++i) {
    std::array<double, 3> v{0.0, 0.0, 0.0};
    if (burst.speed.has_value()) {
      const double s = *burst.speed;
      v = {random.next_gaussian() * s, random.next_gaussian() * s, random.next_gaussian() * s};
    }
    const std::array<double, 3> p = {
        feet[0] + width * ((2.0 * random.next_double() - 1.0) * 1.0),
        feet[1] + height * random.next_double() + burst.y,
        feet[2] + width * ((2.0 * random.next_double() - 1.0) * 1.0),
    };
    emit(p, v);
  }
}

/// `LivingEntity.handleEntityEvent(46)`.
inline void living_teleport_particles(LegacyRandom& random, std::array<double, 3> from, std::array<double, 3> to,
                                      double width, double height,
                                      const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  for (int i = 0; i < 128; ++i) {
    const double d = static_cast<double>(i) / 127.0;
    const std::array<double, 3> velocity = {
        static_cast<double>((random.next_float() - 0.5f) * 0.2f),
        static_cast<double>((random.next_float() - 0.5f) * 0.2f),
        static_cast<double>((random.next_float() - 0.5f) * 0.2f),
    };
    const std::array<double, 3> position = {
        from[0] + d * (to[0] - from[0]) + (random.next_double() - 0.5) * width * 2.0,
        from[1] + d * (to[1] - from[1]) + random.next_double() * height,
        from[2] + d * (to[2] - from[2]) + (random.next_double() - 0.5) * width * 2.0,
    };
    emit(position, velocity);
  }
}

namespace detail {
inline std::array<double, 3> rotate_x(std::array<double, 3> v, float angle) {
  const double c = std::cos(static_cast<double>(angle));
  const double s = std::sin(static_cast<double>(angle));
  return {v[0], v[1] * c + v[2] * s, v[2] * c - v[1] * s};
}
inline std::array<double, 3> rotate_y(std::array<double, 3> v, float angle) {
  const double c = std::cos(static_cast<double>(angle));
  const double s = std::sin(static_cast<double>(angle));
  return {v[0] * c + v[2] * s, v[1], v[2] * c - v[0] * s};
}
}  // namespace detail

/// `LivingEntity.spawnItemParticles(stack, count)`.
inline void item_use_particles(LegacyRandom& random, float pitch, float yaw, std::array<double, 3> position, double eye_y,
                               std::uint32_t count,
                               const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  constexpr float deg_to_rad = static_cast<float>(std::numbers::pi / 180.0);
  const float x_rot = -pitch * deg_to_rad;
  const float y_rot = -yaw * deg_to_rad;
  for (std::uint32_t i = 0; i < count; ++i) {
    std::array<double, 3> d = {
        (static_cast<double>(random.next_float()) - 0.5) * 0.1,
        static_cast<double>(random.next_float()) * 0.1 + 0.1,
        0.0,
    };
    d = detail::rotate_x(d, x_rot);
    d = detail::rotate_y(d, y_rot);
    const double y = static_cast<double>(-random.next_float()) * 0.6 - 0.3;
    std::array<double, 3> p = {(static_cast<double>(random.next_float()) - 0.5) * 0.3, y, 0.6};
    p = detail::rotate_x(p, x_rot);
    p = detail::rotate_y(p, y_rot);
    emit({p[0] + position[0], p[1] + eye_y, p[2] + position[2]}, {d[0], d[1] + 0.05, d[2]});
  }
}

/// `ParticleUtils.spawnParticlesOnBlockFaces` with `UniformInt.of(min, max)`.
inline void on_block_faces_between(LegacyRandom& random, std::array<std::int32_t, 3> pos, std::int32_t min,
                                   std::int32_t max,
                                   const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  constexpr std::array<std::array<std::int32_t, 3>, 6> faces = {{
      {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0},
  }};
  for (const auto& face : faces) {
    const std::int32_t count = random.next_int_bound(max - min + 1) + min;
    for (std::int32_t n = 0; n < count; ++n) {
      std::array<double, 3> speed{};
      for (int i = 0; i < 3; ++i) speed[i] = next_double_between(random, -0.5, 0.5);
      std::array<double, 3> p{};
      std::array<double, 3> v{};
      for (int i = 0; i < 3; ++i) {
        const double center = static_cast<double>(pos[i]) + 0.5;
        if (face[i] == 0) {
          p[i] = center + next_double_between(random, -0.5, 0.5);
          v[i] = speed[i];
        } else {
          p[i] = center + static_cast<double>(face[i]) * 0.55;
        }
      }
      emit(p, v);
    }
  }
}

/// `ParticleUtils.spawnParticlesOnBlockFaces(level, pos, particle, UniformInt.of(3, 5))`.
inline void on_block_faces(LegacyRandom& random, std::array<std::int32_t, 3> pos,
                           const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  on_block_faces_between(random, pos, 3, 5, emit);
}

/// `ParticleUtils.spawnParticlesAlongAxis(axis, level, pos, 0.125, particle, UniformInt.of(min, max))`.
inline void along_axis(LegacyRandom& random, std::size_t axis, std::array<std::int32_t, 3> pos,
                       std::pair<std::int32_t, std::int32_t> range,
                       const std::function<void(std::array<double, 3>, std::array<double, 3>)>& emit) {
  const auto [min, max] = range;
  const std::int32_t count = random.next_int_bound(max - min + 1) + min;
  for (std::int32_t n = 0; n < count; ++n) {
    std::array<double, 3> p{};
    std::array<double, 3> v{};
    for (std::size_t i = 0; i < 3; ++i) {
      p[i] = static_cast<double>(pos[static_cast<int>(i)]) + 0.5 +
             next_double_between(random, -1.0, 1.0) * (i == axis ? 0.5 : 0.125);
      v[i] = (i == axis) ? next_double_between(random, -1.0, 1.0) : 0.0;
    }
    emit(p, v);
  }
}

}  // namespace facile::core::particle_state

