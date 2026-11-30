#include "facile/renderer/fog.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <utility>

namespace {

using facile::renderer::fog::FogData;
using facile::renderer::fog::FogInputs;
using facile::renderer::fog::FogSky;
using facile::renderer::fog::FogState;
using facile::renderer::fog::FogTables;
using facile::renderer::fog::FogType;
using facile::renderer::fog::EnvironmentSettings;
using facile::renderer::fog::FluidFogModifier;
using facile::renderer::fog::FluidFogModifiers;
using facile::renderer::fog::NearPlane;
using facile::renderer::fog::FluidKind;

bool near(float a, float b, float eps = 1.0e-5f) { return std::abs(a - b) < eps; }

FogInputs inputs(const FogSky& sky) {
  FogInputs in{};
  in.fog_type = FogType::Atmospheric;
  in.sky = sky;
  in.water_fog_color = {0.0f, 0.0f, 0.2f};
  in.biome = 0;
  in.render_distance_chunks = 12;
  in.distant_terrain = false;
  in.cloud_range_chunks = 128;
  in.camera_y = 70.0;
  in.min_y = -64;
  in.flat = false;
  in.forward = {0.0f, 0.0f, 1.0f};
  in.rain = 0.0f;
  in.thunder = 0.0f;
  in.skybox = true;
  in.environment = EnvironmentSettings{};
  in.fluid_fog = FluidFogModifiers{};
  return in;
}

FogInputs inputs_with(const FogInputs& input, const EnvironmentSettings& environment) {
  FogInputs out = input;
  out.environment = environment;
  return out;
}

NearPlane make_near_plane(float pitch_deg) {
  constexpr float DEG_TO_RAD = 3.14159265358979323846f / 180.0f;
  const float yaw = 0.0f;
  const float pitch = pitch_deg * DEG_TO_RAD;
  const float cy = std::cos(-yaw - 3.14159265358979323846f);
  const float sy = std::sin(-yaw - 3.14159265358979323846f);
  const float cp = std::cos(-pitch);
  const float sp = std::sin(-pitch);
  std::array<float, 3> forwards{sy * cp, sp, cy * cp};
  std::array<float, 3> up{sy * -sp, cp, cy * -sp};
  std::array<float, 3> leftv{-cy, 0.0f, sy};

  const double z_near = 0.05;
  const double aspect = 1600.0 / 900.0;
  const double plane_height = std::tan(static_cast<double>(70.0f * DEG_TO_RAD) / 2.0) * z_near;
  auto scale = [](const std::array<float, 3>& v, double by) -> std::array<double, 3> {
    return {static_cast<double>(v[0]) * by, static_cast<double>(v[1]) * by, static_cast<double>(v[2]) * by};
  };
  NearPlane n{};
  n.forward = scale(forwards, z_near);
  n.left = scale(leftv, plane_height * aspect);
  n.up = scale(up, plane_height);
  return n;
}

int test_lava_near_plane_corner() {
  const double surface = 64.0 + 4.0 / 9.0;
  auto fluid = [&](std::array<std::int32_t, 3> b) -> std::optional<std::pair<FluidKind, double>> {
    if (b[1] == 64) return std::make_pair(FluidKind::Lava, 4.0 / 9.0);
    return std::nullopt;
  };
  auto fog_at = [&](double y, float pitch) {
    NearPlane near = make_near_plane(pitch);
    return facile::renderer::fog::camera_fog_type(std::array<double, 3>{0.5, y, 0.5}, near, fluid,
                                                  [](std::array<std::int32_t, 3>) { return false; });
  };
  if (fog_at(surface + 0.02, 0.0f) != FogType::Lava) {
    std::cerr << "lava near plane: expected Lava\n";
    return 1;
  }
  if (fog_at(surface + 0.05, 0.0f) != FogType::Atmospheric) {
    std::cerr << "lava near plane: expected Atmospheric above\n";
    return 2;
  }
  if (fog_at(surface - 0.01, -90.0f) != FogType::Atmospheric) {
    std::cerr << "lava near plane: looking up should be atmospheric\n";
    return 3;
  }
  return 0;
}

int test_dragon_fight_skips_sky() {
  using enum FogType;
  if (!facile::renderer::fog::sky_pass_skipped(Atmospheric, false, true)) return 10;
  if (!facile::renderer::fog::sky_pass_skipped(Water, false, true)) return 11;
  if (!facile::renderer::fog::sky_pass_skipped(Lava, false, false)) return 12;
  if (!facile::renderer::fog::sky_pass_skipped(PowderSnow, false, false)) return 13;
  if (!facile::renderer::fog::sky_pass_skipped(Atmospheric, true, false)) return 14;
  if (facile::renderer::fog::sky_pass_skipped(Atmospheric, false, false)) return 15;
  if (facile::renderer::fog::sky_pass_skipped(Water, false, false)) return 16;
  return 0;
}

int test_boss_world_fog_closes_in() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  sky.cloud_fog_end = 2048.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.boss_world_fog = true;
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!(near(fog.environmental_start, 0.0f) && near(fog.environmental_end, 96.0f))) return 20;
  if (!(near(fog.sky_end, 96.0f) && near(fog.cloud_end, 96.0f))) return 21;
  in.fog_type = FogType::Water;
  FogData water = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(water.environmental_start, -8.0f)) return 22;
  return 0;
}

int test_fog_off_clears_nether() {
  FogSky nether{};
  nether.fog_start = 10.0f;
  nether.fog_end = 96.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(nether);
  in.skybox = false;
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(fog.environmental_end, 96.0f)) return 30;
  facile::renderer::fog::clear_distance_fog(fog, in);
  if (!(fog.environmental_start >= 1.0e9f && fog.render_distance_start >= 1.0e9f)) return 31;
  return 0;
}

int test_environment_moves_effect_fog_and_colours() {
  FogSky sky{};
  sky.fog_start = 10.0f;
  sky.fog_end = 96.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  EnvironmentSettings environment{};
  environment.powder_snow_fog = 0xFF0000u;
  environment.blindness_fog_distance = 40.0f;
  environment.water_fog_brightening = 0.0f;
  FogInputs in = inputs(sky);
  in.blindness = std::make_pair(-1, true);
  in.environment = environment;
  FogData blind = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(blind.environmental_end, 40.0f)) return 40;

  in.blindness = std::nullopt;
  in.fog_type = FogType::PowderSnow;
  FogData powder = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!(near(powder.color[0], 1.0f) && near(powder.color[1], 0.0f) && near(powder.color[2], 0.0f))) return 41;

  FogState state{};
  for (int i = 0; i < 600; ++i) state.tick(true, false);
  in.fog_type = FogType::Water;
  in.water_fog_color = {0.1f, 0.2f, 0.4f};
  FogData washed = facile::renderer::fog::setup_fog(tables, state, inputs_with(in, EnvironmentSettings{}));
  if (!near(washed.color[2], 1.0f)) return 42;
  FogData kept = facile::renderer::fog::setup_fog(tables, state, in);
  if (!(near(kept.color[0], 0.1f) && near(kept.color[1], 0.2f) && near(kept.color[2], 0.4f))) return 43;
  return 0;
}

int test_fluid_modifier_scales_and_colours_last() {
  FogSky sky{};
  sky.fog_start = 10.0f;
  sky.fog_end = 96.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.fog_type = FogType::Lava;
  in.fire_resistance = true;
  FogData vanilla = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!(near(vanilla.environmental_start, 0.0f) && near(vanilla.environmental_end, 5.0f))) return 50;
  in.fluid_fog.lava = FluidFogModifier{0x00FF00u, 2.0f, 0.5f};
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!(near(fog.color[0], 0.0f) && near(fog.color[1], 1.0f) && near(fog.color[2], 0.0f))) return 51;
  if (!(near(fog.environmental_start, 5.0f) && near(fog.environmental_end, 10.0f))) return 52;
  if (!(near(fog.sky_end, 10.0f) && near(fog.cloud_end, 10.0f))) return 53;
  return 0;
}

int test_fog_off_keeps_fluid_and_effect_fog() {
  FogSky sky{};
  sky.fog_start = 10.0f;
  sky.fog_end = 96.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  auto kept = [&](FogInputs in) {
    FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
    FogData before = fog;
    facile::renderer::fog::clear_distance_fog(fog, in);
    return fog == before;
  };
  for (FogType ft : {FogType::Lava, FogType::PowderSnow, FogType::Water}) {
    FogInputs in = inputs(sky);
    in.fog_type = ft;
    if (!kept(in)) return 60;
  }
  {
    FogInputs in = inputs(sky);
    in.blindness = std::make_pair(100, false);
    if (!kept(in)) return 61;
  }
  {
    FogInputs in = inputs(sky);
    in.darkness = 0.5f;
    if (!kept(in)) return 62;
  }
  {
    FogInputs in = inputs(sky);
    in.boss_world_fog = true;
    if (!kept(in)) return 63;
  }
  return 0;
}

int test_boss_darkening_dims_fog_color() {
  FogSky sky{};
  sky.fog_color = {1.0f, 1.0f, 1.0f};
  sky.sky_color = {1.0f, 1.0f, 1.0f};
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.skybox = false;
  in.darken_world = 1.0f;
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(fog.color[0], 0.7f)) return 70;
  if (!near(fog.color[1], 0.6f)) return 71;
  if (!near(fog.color[2], 0.6f)) return 72;
  return 0;
}

int test_void_darkness_starts_32_above_floor() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  sky.fog_color = {0.5f, 0.5f, 0.5f};
  sky.sky_color = {0.5f, 0.5f, 0.5f};
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.min_y = 0;
  in.camera_y = 16.0;
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(fog.color[0], 0.5f * 0.25f)) return 80;
  in.camera_y = 32.0;
  FogData fog2 = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(fog2.color[0], 0.5f)) return 81;
  return 0;
}

int test_render_distance_fog_span() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  sky.fog_color = {0.5f, 0.5f, 0.5f};
  sky.sky_color = {0.5f, 0.5f, 0.5f};
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, inputs(sky));
  if (!near(fog.render_distance_start, 192.0f - 19.2f, 1.0e-4f)) return 90;
  if (!near(fog.render_distance_end, 192.0f)) return 91;
  if (!near(fog.sky_end, 192.0f)) return 92;
  return 0;
}

int test_distant_atmosphere_extends() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.render_distance_chunks = 1024;
  in.distant_terrain = true;
  FogData fog = facile::renderer::fog::setup_fog(tables, FogState{}, in);
  if (!near(fog.environmental_end, 16384.0f)) return 100;
  in.fog_type = FogType::Water;
  if (!near(facile::renderer::fog::setup_fog(tables, FogState{}, in).environmental_end, 24.0f)) return 101;
  in.fog_type = FogType::Atmospheric;
  in.darkness = 1.0f;
  if (!near(facile::renderer::fog::setup_fog(tables, FogState{}, in).environmental_end, 15.0f)) return 102;
  in.darkness = std::nullopt;
  in.boss_world_fog = true;
  if (!near(facile::renderer::fog::setup_fog(tables, FogState{}, in).environmental_end, 96.0f)) return 103;
  return 0;
}

int test_cloud_fog_ends_at_cloud_distance() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  sky.cloud_fog_end = 2048.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.render_distance_chunks = 2;
  in.cloud_range_chunks = 64;
  if (!near(facile::renderer::fog::setup_fog(tables, FogState{}, in).cloud_end, 1024.0f)) return 110;
  in.cloud_range_chunks = 128;
  if (!near(facile::renderer::fog::setup_fog(tables, FogState{}, in).cloud_end, 2048.0f)) return 111;
  return 0;
}

int test_water_vision_ramps() {
  FogState s{};
  for (int i = 0; i < 100; ++i) s.tick(true, false);
  if (!near(s.water_vision(true), 0.6f, 1.0e-6f)) return 120;
  for (int i = 0; i < 500; ++i) s.tick(true, false);
  if (!near(s.water_vision(true), 1.0f)) return 121;
  if (!near(s.water_vision(false), 0.0f)) return 122;
  return 0;
}

int test_clear_water_sees_far() {
  FogSky sky{};
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogInputs in = inputs(sky);
  in.fog_type = FogType::Water;
  FogState state{};
  state.tick(true, false);
  FogData first = facile::renderer::fog::setup_fog(tables, state, in);
  if (!near(first.environmental_end, 24.0f)) return 130;
  for (int i = 0; i < 600; ++i) state.tick(true, false);
  FogData settled = facile::renderer::fog::setup_fog(tables, state, in);
  if (!near(settled.environmental_end, 96.0f)) return 131;
  in.full_water_vision = true;
  FogState fresh{};
  fresh.tick(true, false);
  FogData clear = facile::renderer::fog::setup_fog(tables, fresh, in);
  if (!near(clear.environmental_end, settled.environmental_end)) return 132;
  if (clear.color != settled.color) return 133;
  return 0;
}

int test_settled_rain_fog() {
  if (!near(facile::renderer::fog::rain_fog_target(1.0f, 15, false), 0.5f)) return 140;
  if (!near(facile::renderer::fog::rain_fog_target(1.0f, 8, true), 0.0f)) return 141;
  FogState start{};
  start.rain_fog_multiplier = 0.1f;
  FogState settled = start;
  facile::renderer::fog::settle_rain_fog(settled, 0.5f, 15, true);
  if (!near(settled.rain_fog_multiplier, 0.5f)) return 142;
  FogState eased = start;
  facile::renderer::fog::update_rain_fog(eased, 0.5f, 15, true, 1.0f);
  float expected = 0.1f + (0.5f - 0.1f) * 1.0f * 0.2f;
  if (eased.rain_fog_multiplier != expected) return 143; // bit-exact as in Rust to_bits compare
  return 0;
}

int test_rain_fog_pulls_fog_in() {
  FogSky sky{};
  sky.fog_end = 1024.0f;
  FogTables tables = FogTables::with_uniform(1, 1.0f);
  FogState state{};
  state.rain_fog_multiplier = 1.0f;
  FogData fog = facile::renderer::fog::setup_fog(tables, state, inputs(sky));
  if (!near(fog.environmental_start, -160.0f)) return 150;
  if (!near(fog.environmental_end, 768.0f)) return 151;
  return 0;
}

int test_spectator_water_vision_faster() {
  FogState swimmer{};
  FogState spectator{};
  for (int i = 0; i < 60; ++i) {
    swimmer.tick(true, false);
    spectator.tick(true, true);
  }
  if (!near(swimmer.water_vision(true), 0.36f, 1.0e-6f)) return 160;
  if (!near(spectator.water_vision(true), 1.0f)) return 161;
  spectator.tick(false, true);
  if (spectator.water_vision_time != 590) return 162;
  return 0;
}

} // namespace

int main() {
  struct Case { const char* name; int (*fn)(); };
  const Case cases[] = {
      {"lava_near_plane_corner", test_lava_near_plane_corner},
      {"dragon_fight_skips_sky", test_dragon_fight_skips_sky},
      {"boss_world_fog_closes_in", test_boss_world_fog_closes_in},
      {"fog_off_clears_nether", test_fog_off_clears_nether},
      {"environment_moves_effect_fog_and_colours", test_environment_moves_effect_fog_and_colours},
      {"fluid_modifier_scales_and_colours_last", test_fluid_modifier_scales_and_colours_last},
      {"fog_off_keeps_fluid_and_effect_fog", test_fog_off_keeps_fluid_and_effect_fog},
      {"boss_darkening_dims_fog_color", test_boss_darkening_dims_fog_color},
      {"void_darkness_starts_32_above_floor", test_void_darkness_starts_32_above_floor},
      {"render_distance_fog_span", test_render_distance_fog_span},
      {"distant_atmosphere_extends", test_distant_atmosphere_extends},
      {"cloud_fog_ends_at_cloud_distance", test_cloud_fog_ends_at_cloud_distance},
      {"water_vision_ramps", test_water_vision_ramps},
      {"clear_water_sees_far", test_clear_water_sees_far},
      {"settled_rain_fog", test_settled_rain_fog},
      {"rain_fog_pulls_fog_in", test_rain_fog_pulls_fog_in},
      {"spectator_water_vision_faster", test_spectator_water_vision_faster},
  };
  for (const auto& c : cases) {
    int rc = c.fn();
    if (rc != 0) {
      std::cerr << "FAIL " << c.name << " rc=" << rc << "\n";
      return rc;
    }
  }
  std::cout << "ok fog_port tests=" << (sizeof(cases) / sizeof(cases[0])) << "\n";
  return 0;
}
