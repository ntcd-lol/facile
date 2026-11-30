#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "facile/core/random.hpp"

namespace facile::renderer::fog {

enum class FogType : std::uint8_t {
  Atmospheric = 0,
  Water = 1,
  Lava = 2,
  PowderSnow = 3,
};

struct FogData {
  std::array<float, 4> color{0.0f, 0.0f, 0.0f, 1.0f};
  float environmental_start = 0.0f;
  float environmental_end = 0.0f;
  float render_distance_start = 0.0f;
  float render_distance_end = 0.0f;
  float sky_end = 0.0f;
  float cloud_end = 0.0f;

  bool operator==(const FogData&) const = default;
};

struct FogSky {
  std::array<float, 3> sky_color{0.0f, 0.0f, 0.0f};
  std::array<float, 3> fog_color{0.0f, 0.0f, 0.0f};
  std::array<float, 4> sunrise_color{0.0f, 0.0f, 0.0f, 0.0f};
  float sun_angle = 0.0f;
  float fog_start = 0.0f;
  float fog_end = 1024.0f;
  float cloud_fog_end = 2048.0f;
};

struct FogTables {
  std::vector<float> water_fog_end;

  static FogTables with_uniform(std::size_t biomes, float value = 1.0f) {
    return FogTables{std::vector<float>(biomes, value)};
  }
};

struct FogState {
  std::int32_t water_vision_time = 0;
  float rain_fog_multiplier = 0.0f;
  float block_light_flicker = 0.0f;
  facile::core::LegacyRandom flicker_random{0};

  void tick_flicker() {
    auto& r = flicker_random;
    const float a = r.next_float();
    const float b = r.next_float();
    const float c = r.next_float();
    const float d = r.next_float();
    block_light_flicker += (a - b) * c * d * 0.1f;
    block_light_flicker *= 0.9f;
  }

  void tick(bool eye_in_water, bool spectator) {
    if (eye_in_water) {
      water_vision_time = std::min(water_vision_time + (spectator ? 10 : 1), 600);
    } else {
      water_vision_time = std::max(water_vision_time - 10, 0);
    }
  }

  [[nodiscard]] float water_vision(bool eye_in_water) const {
    return water_vision_over(eye_in_water, 600.0f);
  }

  [[nodiscard]] float water_vision_over(bool eye_in_water, float ticks) const {
    if (!eye_in_water) return 0.0f;
    const float t = static_cast<float>(water_vision_time) * 600.0f / ticks;
    if (t >= 600.0f) return 1.0f;
    const float a = std::clamp(t / 100.0f, 0.0f, 1.0f);
    const float b = t < 100.0f ? 0.0f : std::clamp((t - 100.0f) / 500.0f, 0.0f, 1.0f);
    return a * 0.6f + b * 0.39999998f;
  }
};

struct NearPlane {
  std::array<double, 3> forward{0.0, 0.0, 0.0};
  std::array<double, 3> left{0.0, 0.0, 0.0};
  std::array<double, 3> up{0.0, 0.0, 0.0};

  [[nodiscard]] std::array<std::array<double, 3>, 5> points() const {
    auto corner = [&](double up_s, double left_s) -> std::array<double, 3> {
      return {
          forward[0] + up[0] * up_s + left[0] * left_s,
          forward[1] + up[1] * up_s + left[1] * left_s,
          forward[2] + up[2] * up_s + left[2] * left_s,
      };
    };
    return {forward, corner(1.0, 1.0), corner(1.0, -1.0), corner(-1.0, 1.0), corner(-1.0, -1.0)};
  }
};

enum class FluidKind : std::uint8_t { None = 0, Water = 1, Lava = 2 };

struct EnvironmentSettings {
  std::optional<std::uint32_t> powder_snow_fog;
  float blindness_fog_distance = 5.0f;
  float darkness_fog_distance = 15.0f;
  float boss_fog_distance = 96.0f;
  float water_fog_brightening = 1.0f;
  float water_fog_brightening_time = 600.0f;
};

struct FluidFogModifier {
  std::optional<std::uint32_t> color;
  float radius = 1.0f;
  float fade = 1.0f;
};

struct FluidFogModifiers {
  std::optional<FluidFogModifier> water;
  std::optional<FluidFogModifier> lava;
};

struct FogInputs {
  FogType fog_type = FogType::Atmospheric;
  FogSky sky{};
  std::array<float, 3> water_fog_color{0.0f, 0.0f, 0.2f};
  std::uint16_t biome = 0;
  std::int32_t render_distance_chunks = 12;
  bool distant_terrain = false;
  std::int32_t cloud_range_chunks = 128;
  double camera_y = 70.0;
  std::int32_t min_y = -64;
  bool flat = false;
  std::array<float, 3> forward{0.0f, 0.0f, 1.0f};
  float rain = 0.0f;
  float thunder = 0.0f;
  bool skybox = true;
  std::optional<std::pair<std::int32_t, bool>> blindness;
  std::optional<float> darkness;
  float darken_world = 0.0f;
  bool boss_world_fog = false;
  bool spectator = false;
  bool fire_resistance = false;
  bool full_water_vision = false;
  float night_vision = 0.0f;
  EnvironmentSettings environment{};
  FluidFogModifiers fluid_fog{};
};

inline std::array<float, 3> rgb(std::uint32_t c) {
  return {
      static_cast<float>((c >> 16) & 255u) / 255.0f,
      static_cast<float>((c >> 8) & 255u) / 255.0f,
      static_cast<float>(c & 255u) / 255.0f,
  };
}

template <typename FluidFn, typename PowderFn>
FogType camera_fog_type(const std::array<double, 3>& camera, const NearPlane& near, FluidFn&& fluid,
                        PowderFn&& powder_snow) {
  auto block = [](const std::array<double, 3>& p) -> std::array<std::int32_t, 3> {
    return {static_cast<std::int32_t>(std::floor(p[0])), static_cast<std::int32_t>(std::floor(p[1])),
            static_cast<std::int32_t>(std::floor(p[2]))};
  };
  const auto b = block(camera);
  if (auto cam_fluid = fluid(b)) {
    if (cam_fluid->first == FluidKind::Water &&
        camera[1] < static_cast<double>(b[1]) + cam_fluid->second) {
      return FogType::Water;
    }
  }
  for (const auto& point : near.points()) {
    const std::array<double, 3> p{camera[0] + point[0], camera[1] + point[1], camera[2] + point[2]};
    const auto bp = block(p);
    auto f = fluid(bp);
    if (f && f->first == FluidKind::Lava) {
      if (p[1] <= static_cast<double>(bp[1]) + f->second) return FogType::Lava;
      continue;
    }
    if (powder_snow(bp)) return FogType::PowderSnow;
  }
  return FogType::Atmospheric;
}

inline float rain_fog_target(float rain, std::uint8_t sky_light, bool biome_rains) {
  const float sky = std::clamp((static_cast<float>(sky_light) - 8.0f) / 7.0f, 0.0f, 1.0f);
  return rain * sky * (biome_rains ? 1.0f : 0.5f);
}

inline bool sky_pass_skipped(FogType fog_type, bool effect_blocks_sky, bool boss_world_fog) {
  return fog_type == FogType::Lava || fog_type == FogType::PowderSnow || effect_blocks_sky || boss_world_fog;
}

inline void update_rain_fog(FogState& state, float rain, std::uint8_t sky_light, bool biome_rains,
                            float delta_ticks) {
  const float target = rain_fog_target(rain, sky_light, biome_rains);
  state.rain_fog_multiplier += (target - state.rain_fog_multiplier) * delta_ticks * 0.2f;
}

inline void settle_rain_fog(FogState& state, float rain, std::uint8_t sky_light, bool biome_rains) {
  state.rain_fog_multiplier = rain_fog_target(rain, sky_light, biome_rains);
}

inline FogData setup_fog(const FogTables& tables, const FogState& state, const FogInputs& input) {
  const float rd = static_cast<float>(input.render_distance_chunks) * 16.0f;
  const FogSky& sky = input.sky;
  const bool eye_in_water = input.fog_type == FogType::Water;
  const float water_vision =
      (input.full_water_vision && eye_in_water) ? 1.0f : state.water_vision(eye_in_water);

  std::array<float, 3> color{0.0f, 0.0f, 0.0f};
  switch (input.fog_type) {
    case FogType::Lava:
      color = rgb(0x991A00u);
      break;
    case FogType::PowderSnow:
      color = rgb(input.environment.powder_snow_fog.value_or(0x9FBACCu));
      break;
    case FogType::Water:
      color = input.water_fog_color;
      break;
    case FogType::Atmospheric: {
      std::array<float, 3> fogc = sky.fog_color;
      if (input.skybox && input.render_distance_chunks >= 4) {
        const float sun_x = std::sin(sky.sun_angle * 3.14159265358979323846f / 180.0f) > 0.0f ? -1.0f : 1.0f;
        const float looking = input.forward[0] * sun_x;
        const float alpha = sky.sunrise_color[3];
        if (looking > 0.0f && alpha > 0.0f) {
          const float t = looking * alpha;
          for (int i = 0; i < 3; ++i) fogc[i] = fogc[i] + (sky.sunrise_color[i] - fogc[i]) * t;
        }
      }
      std::array<float, 3> sky_color = sky.sky_color;
      if (input.rain > 0.0f) {
        const float m = 1.0f - input.rain * 0.5f;
        const float mb = 1.0f - input.rain * 0.4f;
        sky_color = {sky_color[0] * m, sky_color[1] * m, sky_color[2] * mb};
      }
      if (input.thunder > 0.0f) {
        const float m = 1.0f - input.thunder * 0.5f;
        for (float& c : sky_color) c *= m;
      }
      const float sky_fog_end = std::min(512.0f / 16.0f, static_cast<float>(input.render_distance_chunks));
      float mix = std::clamp(sky_fog_end / 32.0f, 0.0f, 1.0f);
      mix = std::fmaf(mix, 0.75f, 0.25f);
      mix = 1.0f - std::pow(mix, 0.25f);
      for (int i = 0; i < 3; ++i) color[i] = fogc[i] + (sky_color[i] - fogc[i]) * mix;
      break;
    }
  }

  const float range = input.flat ? 1.0f : 32.0f;
  float darkness =
      std::clamp((range + static_cast<float>(input.min_y) - static_cast<float>(input.camera_y)) / range, 0.0f, 1.0f);
  if (input.blindness.has_value()) {
    const auto [duration, infinite] = *input.blindness;
    if (!infinite && duration < 20) {
      darkness = std::max(darkness, static_cast<float>(duration) / 20.0f);
    } else {
      darkness = 1.0f;
    }
  } else if (input.darkness.has_value()) {
    darkness = std::max(darkness, *input.darkness);
  }
  if (darkness > 0.0f && input.fog_type != FogType::Lava && input.fog_type != FogType::PowderSnow) {
    const float brightness = (1.0f - darkness) * (1.0f - darkness);
    for (float& c : color) c *= brightness;
  }

  if (input.darken_world > 0.0f) {
    const float t = input.darken_world;
    color[0] += (color[0] * 0.7f - color[0]) * t;
    color[1] += (color[1] * 0.6f - color[1]) * t;
    color[2] += (color[2] * 0.6f - color[2]) * t;
  }

  const auto& env = input.environment;
  float brighten = 0.0f;
  if (eye_in_water && input.full_water_vision) {
    brighten = water_vision;
  } else if (eye_in_water) {
    brighten = state.water_vision_over(true, env.water_fog_brightening_time) * env.water_fog_brightening;
  } else {
    brighten = input.night_vision;
  }
  if (!(color[0] == 0.0f && color[1] == 0.0f && color[2] == 0.0f)) {
    const float scale = 1.0f / std::max({color[0], color[1], color[2]});
    for (float& c : color) c = c + (c * scale - c) * brighten;
  }

  FogData fog{};
  fog.color = {color[0], color[1], color[2], 1.0f};
  fog.environmental_start = 0.0f;
  fog.environmental_end = 1024.0f;
  fog.render_distance_start = 0.0f;
  fog.render_distance_end = rd;
  fog.sky_end = std::min(rd, 512.0f);
  fog.cloud_end = 2048.0f;

  const bool blindness_active = input.blindness.has_value();
  const bool darkness_active = input.darkness.has_value();
  if (input.fog_type == FogType::Lava) {
    if (input.spectator) {
      fog.environmental_start = -8.0f;
      fog.environmental_end = rd * 0.5f;
    } else if (input.fire_resistance) {
      fog.environmental_start = 0.0f;
      fog.environmental_end = 5.0f;
    } else {
      fog.environmental_start = 0.25f;
      fog.environmental_end = 1.0f;
    }
    fog.sky_end = fog.environmental_end;
    fog.cloud_end = fog.environmental_end;
  } else if (input.fog_type == FogType::PowderSnow) {
    if (input.spectator) {
      fog.environmental_start = -8.0f;
      fog.environmental_end = rd * 0.5f;
    } else {
      fog.environmental_start = 0.0f;
      fog.environmental_end = 2.0f;
    }
    fog.sky_end = fog.environmental_end;
    fog.cloud_end = fog.environmental_end;
  } else if (blindness_active) {
    const auto [duration, infinite] = *input.blindness;
    const float end = env.blindness_fog_distance;
    const float distance =
        infinite ? end : rd + (end - rd) * std::min(static_cast<float>(duration) / 20.0f, 1.0f);
    fog.environmental_start = distance * 0.25f;
    fog.environmental_end = distance;
    fog.sky_end = distance * 0.8f;
    fog.cloud_end = distance * 0.8f;
  } else if (darkness_active) {
    const float blend = *input.darkness;
    const float distance = rd + (env.darkness_fog_distance - rd) * blend;
    fog.environmental_start = distance * 0.75f;
    fog.environmental_end = distance;
    fog.sky_end = distance;
    fog.cloud_end = distance;
  } else if (input.fog_type == FogType::Water) {
    fog.environmental_start = -8.0f;
    float factor = 1.0f;
    if (static_cast<std::size_t>(input.biome) < tables.water_fog_end.size()) {
      factor = tables.water_fog_end[static_cast<std::size_t>(input.biome)];
    }
    fog.environmental_end = 96.0f * factor * std::max(water_vision, 0.25f);
    fog.sky_end = fog.environmental_end;
    fog.cloud_end = fog.environmental_end;
  } else {
    fog.environmental_start = sky.fog_start + -160.0f * state.rain_fog_multiplier;
    const float min_end = std::min(sky.fog_end, 96.0f);
    fog.environmental_end = std::max(min_end, sky.fog_end + -256.0f * state.rain_fog_multiplier);
    fog.sky_end = std::min(rd, 512.0f);
    fog.cloud_end = std::min(static_cast<float>(input.cloud_range_chunks * 16), sky.cloud_fog_end);
    if (input.boss_world_fog) {
      fog.environmental_start = std::min(fog.environmental_start, 10.0f);
      fog.environmental_end = std::min(fog.environmental_end, env.boss_fog_distance);
      fog.sky_end = fog.environmental_end;
      fog.cloud_end = fog.environmental_end;
    }
  }

  std::optional<FluidFogModifier> fluid_mod;
  if (input.fog_type == FogType::Lava) fluid_mod = input.fluid_fog.lava;
  else if (input.fog_type == FogType::Water && !blindness_active && !darkness_active)
    fluid_mod = input.fluid_fog.water;

  if (fluid_mod.has_value()) {
    const FluidFogModifier& f = *fluid_mod;
    if (f.color.has_value()) {
      const auto c = rgb(*f.color);
      fog.color = {c[0], c[1], c[2], 1.0f};
    }
    const float end = fog.environmental_end * f.radius;
    const float start = end - (end - fog.environmental_start * f.radius) * f.fade;
    fog.environmental_start = start;
    fog.environmental_end = end;
    fog.sky_end = end;
    fog.cloud_end = end;
  }

  const float span = std::clamp(rd / 10.0f, 4.0f, 64.0f);
  fog.render_distance_start = rd - span;
  fog.render_distance_end = rd;
  if (input.distant_terrain && input.skybox && input.fog_type == FogType::Atmospheric &&
      !blindness_active && !darkness_active && !input.boss_world_fog && sky.fog_end >= 1024.0f) {
    const float scale = std::max(rd / 1024.0f, 1.0f);
    fog.environmental_start *= scale;
    fog.environmental_end *= scale;
  }
  return fog;
}

inline void clear_distance_fog(FogData& fog, const FogInputs& input) {
  if (input.fog_type == FogType::Atmospheric && !input.darkness.has_value() && !input.boss_world_fog &&
      !input.blindness.has_value()) {
    fog.render_distance_start = 1.0e9f;
    fog.render_distance_end = 2.0e9f;
    fog.environmental_start = 1.0e9f;
    fog.environmental_end = 2.0e9f;
  }
}

} // namespace facile::renderer::fog
