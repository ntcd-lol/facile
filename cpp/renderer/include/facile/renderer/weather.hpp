#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "facile/core/random.hpp"

namespace facile::renderer {

// Rain and snow columns around the camera (`WeatherEffectRenderer`).
//
// Vanilla draws each column as one camera-facing quad whose texture
// coordinates run past 0..1 (`v` advances a quarter of the texture per block,
// so `rain.png` repeats every 4 blocks) and relies on a repeating sampler.
// The live renderer repeats UVs inside the atlas sprite in its shader, using
// cached coordinate-only `Parameters`. The reference `tile` path splits
// at whole repeats and remains available for CPU callers and parity probes.

/// `WeatherEffectRenderer.ColumnInstance`.
struct Column {
  std::int32_t x = 0;
  std::int32_t z = 0;
  std::int32_t bottom_y = 0;
  std::int32_t top_y = 0;
  float u_offset = 0.0F;
  float v_offset = 0.0F;
  /// Vanilla packed light (`LightCoordsUtil.pack`: block << 4 | sky << 20).
  std::int32_t light_coords = 0;

  friend bool operator==(const Column&, const Column&) = default;
};

/// One vertex of a column quad, in vanilla's emission order.
struct ColumnVertex {
  /// Camera-relative position.
  std::array<float, 3> pos{};
  /// Texture coordinates before wrapping (the sampler repeats).
  std::array<float, 2> uv{};
  /// ARGB (`ARGB.white(alpha)`).
  std::uint32_t color = 0;
  std::int32_t light_coords = 0;

  friend bool operator==(const ColumnVertex&, const ColumnVertex&) = default;
};

[[nodiscard]] inline std::int32_t wrap_i32(std::uint32_t v) {
  return static_cast<std::int32_t>(v);
}
[[nodiscard]] inline std::int32_t wrapping_mul_i32(std::int32_t a, std::int32_t b) {
  return wrap_i32(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}
[[nodiscard]] inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) {
  return wrap_i32(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

/// The random seed of a column (`extractRenderState`).
[[nodiscard]] inline std::int32_t column_seed(std::int32_t x, std::int32_t z) {
  return (wrapping_add_i32(wrapping_mul_i32(wrapping_mul_i32(x, x), 3121),
                           wrapping_mul_i32(x, 45'238'971))) ^
         (wrapping_add_i32(wrapping_mul_i32(wrapping_mul_i32(z, z), 418'711),
                           wrapping_mul_i32(z, 13761)));
}

/// The column's random source, seeded as `random.setSeed(seed)`.
[[nodiscard]] inline facile::core::LegacyRandom column_random(std::int32_t x, std::int32_t z) {
  return facile::core::LegacyRandom(static_cast<std::int64_t>(column_seed(x, z)));
}

/// Coordinate-only random values. Keep the snow bases as doubles: rounding them
/// before adding the float drift changes vanilla's UVs at rounding boundaries.
struct Parameters {
  float rain_speed = 0.0F;
  float rain_tick_offset = 0.0F;
  std::array<double, 2> snow_base{};
  std::array<float, 2> snow_drift{};

  static Parameters make(std::int32_t x, std::int32_t z) {
    auto rnd = column_random(x, z);
    const float rain_speed = 3.0F + rnd.next_float();
    auto random = column_random(x, z);
    const double u = random.next_double();
    const float du = static_cast<float>(random.next_gaussian());
    const double v = random.next_double();
    const float dv = static_cast<float>(random.next_gaussian());
    Parameters p;
    p.rain_speed = rain_speed;
    p.rain_tick_offset = static_cast<float>(
        wrapping_add_i32(
            wrapping_add_i32(
                wrapping_add_i32(wrapping_mul_i32(wrapping_mul_i32(x, x), 3121),
                                 wrapping_mul_i32(x, 45'238'971)),
                wrapping_mul_i32(wrapping_mul_i32(z, z), 418'711)),
            wrapping_mul_i32(z, 13761)) &
        255);
    p.snow_base = {u, v};
    p.snow_drift = {du, dv};
    return p;
  }

  /// CPU reference for fixtures and GPU differential tests. The public random
  /// source helpers below retain their original draw/advancement semantics.
  [[nodiscard]] Column column(bool snow, std::int64_t ticks, std::int32_t x, std::int32_t bottom_y,
                              std::int32_t top_y, std::int32_t z, std::int32_t light_coords,
                              float partial) const {
    const float time = static_cast<float>(ticks & 131'071LL) + partial;
    if (snow) {
      const float u =
          static_cast<float>(snow_base[0] + static_cast<double>(time * 0.01F * snow_drift[0]));
      const float v =
          static_cast<float>(snow_base[1] + static_cast<double>(time * snow_drift[1] * 0.001F));
      const float fall = -static_cast<float>(static_cast<float>(ticks & 511LL) + partial) / 512.0F;
      const std::int32_t block = (light_coords >> 4) & 15;
      const std::int32_t sky = (light_coords >> 20) & 15;
      return Column{x, z, bottom_y, top_y, u, fall + v,
                    (((block * 3 + 15) / 4) << 4) | (((sky * 3 + 15) / 4) << 20)};
    }
    const float offset =
        -((static_cast<float>(ticks & 131'071LL) + rain_tick_offset) + partial) / 32.0F *
        rain_speed;
    return Column{x, z, bottom_y, top_y, 0.0F, std::fmod(offset, 32.0F), light_coords};
  }
};

/// Direct-mapped 32x32 cache: at most 1024 coordinate keys, including after
/// teleports or radius changes. Full keys disambiguate collisions and wrapping.
/// Nothing world-dependent is cached, so dimension/biome/pack changes need no
/// invalidation; the caller still samples heights, precipitation and light.
struct ParameterCache {
  struct Entry {
    std::pair<std::int32_t, std::int32_t> key{};
    Parameters parameters{};
  };
  std::array<std::optional<Entry>, 32 * 32> entries{};

  Parameters get(std::int32_t x, std::int32_t z) {
    const std::size_t index =
        static_cast<std::size_t>(((static_cast<std::uint32_t>(z) & 31U) * 32U +
                                  (static_cast<std::uint32_t>(x) & 31U)));
    auto& entry = entries[index];
    if (entry.has_value() && entry->key.first == x && entry->key.second == z) {
      return entry->parameters;
    }
    Parameters parameters = Parameters::make(x, z);
    entry = Entry{{x, z}, parameters};
    return parameters;
  }
};

/// One unsplit camera-relative weather vertex. UV animation and atlas-local
/// repetition happen in the weather shader, rather than rebuilding tiled quads.
struct Vertex {
  std::array<float, 3> pos{};
  std::array<float, 2> uv{};
  std::array<float, 4> rect{};
  std::array<float, 4> animation{};
  std::array<std::uint32_t, 4> bases{};
  std::uint32_t color = 0;
  std::uint32_t light = 0;
  std::uint32_t snow = 0;
};

/// Current ticks are masked on the CPU before conversion to float, including
/// negative/large tick values. Do not use the renderer's unbounded game_time.
struct Time {
  std::array<float, 4> values{};

  static Time make(std::int64_t ticks, float partial) {
    return Time{{static_cast<float>(ticks & 131'071LL), static_cast<float>(ticks & 511LL),
                 partial, 0.0F}};
  }
};

/// `createRainColumnInstance`.
[[nodiscard]] inline Column rain_column(facile::core::LegacyRandom& random, std::int64_t ticks,
                                        std::int32_t x, std::int32_t bottom_y, std::int32_t top_y,
                                        std::int32_t z, std::int32_t light_coords, float partial) {
  const std::int32_t wrapped_ticks = static_cast<std::int32_t>(ticks & 131'071LL);
  const std::int32_t tick_offset =
      wrapping_add_i32(
          wrapping_add_i32(
              wrapping_add_i32(wrapping_mul_i32(wrapping_mul_i32(x, x), 3121),
                               wrapping_mul_i32(x, 45'238'971)),
              wrapping_mul_i32(wrapping_mul_i32(z, z), 418'711)),
          wrapping_mul_i32(z, 13761)) &
      0xFF;
  const float speed = 3.0F + random.next_float();
  const float offset =
      -static_cast<float>(static_cast<float>(wrapped_ticks + tick_offset) + partial) / 32.0F *
      speed;
  return Column{x, z, bottom_y, top_y, 0.0F, std::fmod(offset, 32.0F), light_coords};
}

/// `createSnowColumnInstance`: snow drifts sideways and is brightened.
[[nodiscard]] inline Column snow_column(facile::core::LegacyRandom& random, std::int64_t ticks,
                                        std::int32_t x, std::int32_t bottom_y, std::int32_t top_y,
                                        std::int32_t z, std::int32_t light_coords, float partial) {
  const std::int32_t wrapped_ticks = static_cast<std::int32_t>(ticks & 131'071LL);
  const float time = static_cast<float>(wrapped_ticks) + partial;
  const double u_rand = random.next_double();
  const float u =
      static_cast<float>(u_rand + static_cast<double>(time * 0.01F * static_cast<float>(random.next_gaussian())));
  const double v_rand = random.next_double();
  const float v =
      static_cast<float>(v_rand + static_cast<double>(time * static_cast<float>(random.next_gaussian()) * 0.001F));
  const float v_offset = -static_cast<float>(static_cast<float>(ticks & 511LL) + partial) / 512.0F;
  const std::int32_t block = (light_coords >> 4) & 15;
  const std::int32_t sky = (light_coords >> 20) & 15;
  return Column{x, z, bottom_y, top_y, u, v_offset + v,
                (((block * 3 + 15) / 4) << 4) | (((sky * 3 + 15) / 4) << 20)};
}

namespace detail {

[[nodiscard]] inline const std::array<std::pair<float, float>, 32 * 32>& column_sizes() {
  static const std::array<std::pair<float, float>, 32 * 32> sizes = [] {
    std::array<std::pair<float, float>, 32 * 32> out{};
    for (std::size_t index = 0; index < out.size(); ++index) {
      const float delta_x = static_cast<float>(index % 32) - 16.0F;
      const float delta_z = static_cast<float>(index / 32) - 16.0F;
      const float distance =
          static_cast<float>(std::sqrt(static_cast<double>(delta_x * delta_x + delta_z * delta_z)));
      out[index] = {-delta_z / distance, delta_x / distance};
    }
    return out;
  }();
  return sizes;
}

}  // namespace detail

[[nodiscard]] inline std::pair<float, float> column_size(std::size_t index) {
  return detail::column_sizes()[index];
}

/// `prepareInstances` for one column: rain uses `max_alpha` 1, snow 0.8.
[[nodiscard]] inline std::array<ColumnVertex, 4> column_quad(const Column& column,
                                                             std::array<double, 3> camera,
                                                             float max_alpha, std::int32_t radius,
                                                             float intensity) {
  const float radius_sq = static_cast<float>(radius * radius);
  const float relative_x =
      static_cast<float>(static_cast<double>(column.x) + 0.5 - camera[0]);
  const float relative_z =
      static_cast<float>(static_cast<double>(column.z) + 0.5 - camera[2]);
  const float distance_sq = relative_x * relative_x + relative_z * relative_z;
  const float t = std::min(distance_sq / radius_sq, 1.0F);
  const float alpha = (max_alpha + t * (0.5F - max_alpha)) * intensity;
  const std::uint32_t color =
      (static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(alpha * 255.0F))) << 24) |
      0xFF'FFFFU;
  const std::int32_t cam_x = static_cast<std::int32_t>(std::floor(camera[0]));
  const std::int32_t cam_z = static_cast<std::int32_t>(std::floor(camera[2]));
  const std::int32_t index = (column.z - cam_z + 16) * 32 + (column.x - cam_x + 16);
  const auto [size_x, size_z] = column_size(static_cast<std::size_t>(index));
  const float half_x = size_x / 2.0F;
  const float half_z = size_z / 2.0F;
  const float x0 = relative_x - half_x;
  const float x1 = relative_x + half_x;
  const float y1 = static_cast<float>(static_cast<double>(column.top_y) - camera[1]);
  const float y0 = static_cast<float>(static_cast<double>(column.bottom_y) - camera[1]);
  const float z0 = relative_z - half_z;
  const float z1 = relative_z + half_z;
  const float u0 = column.u_offset;
  const float u1 = column.u_offset + 1.0F;
  const float v0 = static_cast<float>(column.bottom_y) * 0.25F + column.v_offset;
  const float v1 = static_cast<float>(column.top_y) * 0.25F + column.v_offset;
  auto vertex = [&](std::array<float, 3> pos, std::array<float, 2> uv) {
    return ColumnVertex{pos, uv, color, column.light_coords};
  };
  return {
      vertex({x0, y1, z0}, {u0, v0}),
      vertex({x1, y1, z1}, {u1, v0}),
      vertex({x1, y0, z1}, {u1, v1}),
      vertex({x0, y0, z0}, {u0, v1}),
  };
}

/// Emit a single quad, retaining column_quad's position, fade, UV rounding and
/// light semantics. The zero phase leaves the shader to animate both UV axes.
[[nodiscard]] inline std::array<Vertex, 4> vertices(const Column& column,
                                                    Parameters parameters, bool snow,
                                                    std::array<double, 3> camera,
                                                    std::int32_t radius, float intensity,
                                                    std::array<float, 4> rect) {
  const auto quad =
      column_quad(column, camera, snow ? 0.8F : 1.0F, radius, intensity);
  const std::int32_t lc = column.light_coords;
  const std::uint32_t light =
      static_cast<std::uint32_t>(((lc >> 20) & 15) * 16) |
      (static_cast<std::uint32_t>(((lc >> 4) & 15) * 16) << 8);
  const std::uint64_t u = std::bit_cast<std::uint64_t>(parameters.snow_base[0]);
  const std::uint64_t v = std::bit_cast<std::uint64_t>(parameters.snow_base[1]);
  std::array<Vertex, 4> out{};
  for (std::size_t i = 0; i < 4; ++i) {
    out[i] = Vertex{quad[i].pos,
                    quad[i].uv,
                    rect,
                    {parameters.rain_speed, parameters.rain_tick_offset,
                     parameters.snow_drift[0], parameters.snow_drift[1]},
                    {static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u >> 32),
                     static_cast<std::uint32_t>(v), static_cast<std::uint32_t>(v >> 32)},
                    quad[i].color,
                    light,
                    static_cast<std::uint32_t>(snow ? 1 : 0)};
  }
  return out;
}

/// `a..b` cut at every whole number in between, as consecutive pairs
/// (without allocating: this runs for every column of every frame).
template <typename Fn>
inline void for_pieces(float a, float b, Fn&& emit) {
  const float first = std::floor(a) + 1.0F;
  float prev = a;
  for (int k = 0;; ++k) {
    const float cut = first + static_cast<float>(k);
    if (!(cut < b)) break;
    emit(prev, cut);
    prev = cut;
  }
  emit(prev, b);
}

/// Iterator-returning form for parity with Rust's `pieces` (private in Rust,
/// accessible to module tests). Allocates; `tile` uses `for_pieces` instead.
[[nodiscard]] inline std::vector<std::pair<float, float>> pieces(float a, float b) {
  std::vector<std::pair<float, float>> out;
  for_pieces(a, b, [&](float x, float y) { out.emplace_back(x, y); });
  return out;
}

/// Split a column quad (vertices as `column_quad` emits them: top edge
/// `u0..u1` at `v0`, bottom edge at `v1`) at every whole texture repeat.
/// Each piece gets positions on the quad and texture coordinates in `0..=1`
/// of one repeat, ready to map onto an atlas sprite.
template <typename Fn>
inline void tile(const std::array<ColumnVertex, 4>& quad, Fn&& emit) {
  const auto [u0, v0] = quad[0].uv;
  const auto [u1, v1] = quad[2].uv;
  const auto top_left = quad[0].pos;
  const auto top_right = quad[1].pos;
  const auto bottom_right = quad[2].pos;
  const auto bottom_left = quad[3].pos;
  auto lerp3 = [](std::array<float, 3> a, std::array<float, 3> b, float t) {
    return std::array<float, 3>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                                a[2] + (b[2] - a[2]) * t};
  };
  // Position at fraction s across (u) and t down (v) the quad.
  auto at = [&](float s, float t) {
    return lerp3(lerp3(top_left, top_right, s), lerp3(bottom_left, bottom_right, s), t);
  };
  if (!(u1 > u0 && v1 > v0)) return;
  for_pieces(v0, v1, [&](float va, float vb) {
    const float repeat_v = std::floor(va);
    const float ta = (va - v0) / (v1 - v0);
    const float tb = (vb - v0) / (v1 - v0);
    const float la = va - repeat_v;
    const float lb = vb - repeat_v;
    for_pieces(u0, u1, [&](float ua, float ub) {
      const float repeat_u = std::floor(ua);
      const float sa = (ua - u0) / (u1 - u0);
      const float sb = (ub - u0) / (u1 - u0);
      const float ka = ua - repeat_u;
      const float kb = ub - repeat_u;
      emit(std::array<std::array<float, 3>, 4>{at(sa, ta), at(sb, ta), at(sb, tb), at(sa, tb)},
           std::array<std::array<float, 2>, 4>{
               std::array<float, 2>{ka, la}, std::array<float, 2>{kb, la},
               std::array<float, 2>{kb, lb}, std::array<float, 2>{ka, lb}});
    });
  });
}

}  // namespace facile::renderer
