#include "facile/renderer/border_render.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace facile::renderer;
using facile::core::BorderStatus;

namespace {

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }
bool nearf(float a, float b, float eps = 1.0e-6F) { return std::abs(a - b) <= eps; }

bool check(bool condition, const char* label) {
  if (!condition) std::cerr << "border_render_port_test: " << label << '\n';
  return condition;
}

}  // namespace

int main() {
  // Rust border_render.rs near_wall_is_drawn_and_tinted.
  {
    WorldBorder border;
    border.set_size(100.0);
    BorderRenderState state;
    const std::array<double, 3> camera{40.0, 64.0, 0.0};
    extract_border(border, 0.0F, camera, 128.0, state);
    if (!check(state.alpha > 0.0, "alpha > 0")) return 1;
    if (!check(state.tint == 0x20A0FFu, "tint stationary")) return 1;

    BorderRenderer r;
    if (!check(r.prepare(state, camera, 128.0, 512.0F), "prepare visible")) return 1;
    if (!check(r.take_rebuilt(), "rebuilt after first prepare")) return 1;
    if (!check(!r.take_rebuilt(), "rebuilt cleared")) return 1;

    // East wall first (10 blocks away), then north and south, then west.
    const auto sides = BorderRenderer::sides(state, camera, 128.0);
    const std::vector<std::size_t> expected{3, 2, 0, 1};
    if (!check(sides == expected, "sides order")) return 1;

    const BorderTransforms t = r.transforms(state, camera, 4500);
    if (!check(nearf(t.texture_offset, 0.5F), "texture offset")) return 1;
    if (!check(nearf(t.color[3], static_cast<float>(state.alpha)), "alpha in color")) return 1;

    // Far inside a huge border, nothing is drawn.
    border.set_size(10'000.0);
    extract_border(border, 0.0F, camera, 128.0, state);
    if (!check(state.alpha == 0.0, "alpha zero far inside")) return 1;
    if (!check(!r.prepare(state, camera, 128.0, 512.0F), "prepare not visible")) return 1;
  }

  // Rebuild is triggered when border changes or on invalidate; not when unchanged.
  {
    WorldBorder border;
    border.set_size(100.0);
    BorderRenderState state;
    const std::array<double, 3> camera{40.0, 64.0, 0.0};
    extract_border(border, 0.0F, camera, 128.0, state);
    BorderRenderer r;
    if (!check(r.prepare(state, camera, 128.0, 512.0F), "prepare 1")) return 1;
    if (!check(r.take_rebuilt(), "rebuilt 1")) return 1;
    if (!check(r.prepare(state, camera, 128.0, 512.0F), "prepare 2")) return 1;
    if (!check(!r.take_rebuilt(), "no rebuild same border")) return 1;
    r.invalidate();
    if (!check(r.prepare(state, camera, 128.0, 512.0F), "prepare after invalidate")) return 1;
    if (!check(r.take_rebuilt(), "rebuilt after invalidate")) return 1;
    border.set_size(120.0);
    extract_border(border, 0.0F, camera, 128.0, state);
    if (!check(r.prepare(state, camera, 128.0, 512.0F), "prepare after size change")) return 1;
    if (!check(r.take_rebuilt(), "rebuilt after size change")) return 1;
  }

  // Closest border uses stable Double.compare order (north, south, west, east tie cases).
  {
    BorderRenderState state;
    state.min_x = -10.0;
    state.max_x = 10.0;
    state.min_z = -10.0;
    state.max_z = 10.0;
    const auto sides = state.closest_border(0.0, 0.0);
    // all distances 10.0; original order by side indices 2,0,1,3 stable sort by distance.
    if (!check(sides[0].second == 10.0 && sides[1].second == 10.0 && sides[2].second == 10.0 &&
               sides[3].second == 10.0,
               "equidistant distances")) {
      return 1;
    }
    if (!check(sides[0].first == 2 && sides[1].first == 0 && sides[2].first == 1 && sides[3].first == 3,
               "equidistant stable order")) {
      return 1;
    }
  }

  // extract: deep inside and far outside produce alpha 0; near edge gives tinted alpha.
  {
    WorldBorder border;
    border.set_size(100.0);
    BorderRenderState state;
    extract_border(border, 0.0F, {0.0, 64.0, 0.0}, 10.0, state);
    if (!check(state.alpha == 0.0, "deep inside alpha 0")) return 1;
    extract_border(border, 0.0F, {1000.0, 64.0, 0.0}, 10.0, state);
    if (!check(state.alpha == 0.0, "far outside alpha 0")) return 1;
    border.lerp_to(200.0, 10);
    extract_border(border, 0.0F, {49.0, 64.0, 0.0}, 128.0, state);
    if (!check(state.alpha > 0.0 && state.tint == status_color(BorderStatus::Growing), "growing tint")) return 1;
  }

  std::cout << "ok\n";
  return 0;
}
