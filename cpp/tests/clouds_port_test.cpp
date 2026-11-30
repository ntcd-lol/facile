#include "facile/renderer/clouds.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <set>
#include <utility>
#include <vector>

namespace {

bool vertices_equal(const std::vector<facile::renderer::SkyVertex>& a,
                    const std::vector<facile::renderer::SkyVertex>& b) {
  if (a.size() != b.size()) return false;
  if (a.empty()) return true;
  return std::memcmp(a.data(), b.data(), a.size() * sizeof(facile::renderer::SkyVertex)) == 0;
}

float vec3_length(const std::array<float, 3>& p) {
  return std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
}

std::array<float, 3> cross3(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

std::array<float, 3> sub3(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

} // namespace

int main() {
  using namespace facile::renderer::clouds;

  // cached_mesh_tracks_geometry_but_not_subcell_motion_or_color
  {
    Texture texture{8, 8, std::vector<bool>(64)};
    for (int i = 0; i < 64; ++i) texture.cells[static_cast<std::size_t>(i)] = (i % 3 != 0);
    Input input{};
    input.texture = &texture;
    input.uv = {0.5F, 0.5F};
    input.camera = {1.0, 100.0, 1.0};
    input.time = 0;
    input.partial_tick = 0.0;
    input.range = 2;
    input.fast = false;
    input.color = {1.0F, 1.0F, 1.0F, 1.0F};

    Mesh mesh;
    auto [rebuilt0, uniform0] = mesh.prepare(input);
    (void)uniform0;
    if (!rebuilt0) { std::cerr << "initial rebuild expected\n"; return 1; }
    const auto vertices_snapshot = mesh.vertices;
    const auto* pointer = mesh.vertices.data();
    for (std::int64_t tick = 0; tick < 100; ++tick) {
      input.time = tick;
      input.partial_tick = 0.5;
      input.camera[0] = 2.0;
      input.camera[1] = 101.0;
      input.color = {0.8F, 0.7F, 0.6F, 0.5F};
      const auto [rebuilt, uniform] = mesh.prepare(input);
      if (rebuilt) { std::cerr << "unexpected rebuild at tick " << tick << '\n'; return 2; }
      if (mesh.vertices.data() != pointer) { std::cerr << "pointer changed\n"; return 3; }
      if (!vertices_equal(mesh.vertices, vertices_snapshot)) { std::cerr << "vertices changed\n"; return 4; }
      const float expected_offset1 = static_cast<float>(192.33 - input.camera[1]);
      if (uniform.offset[1] != expected_offset1) { std::cerr << "offset mismatch\n"; return 5; }
      const std::array<float, 4> expected_color = {
          static_cast<float>(static_cast<std::uint8_t>(0.8F * 0.7F * 255.0F)) / 255.0F,
          static_cast<float>(static_cast<std::uint8_t>(0.7F * 0.7F * 255.0F)) / 255.0F,
          static_cast<float>(static_cast<std::uint8_t>(0.6F * 0.7F * 255.0F)) / 255.0F,
          static_cast<float>(static_cast<std::uint8_t>(0.5F * 255.0F)) / 255.0F,
      };
      if (uniform.colors[1] != expected_color) { std::cerr << "color mismatch\n"; return 6; }
      for (const auto& c : uniform.colors) {
        const float expected_a = 127.0F / 255.0F;
        if (c[3] != expected_a) { std::cerr << "alpha mismatch\n"; return 7; }
      }
    }
    const double far_cell = static_cast<double>(kSnapCells) * 12.0 + 1.0;
    const struct { double x, y, z; std::int32_t range; bool fast; } cases[] = {
        {far_cell, 101.0, 1.0, 2, false},
        {far_cell, 101.0, -5.0, 2, false},
        {far_cell, 192.33, -5.0, 2, false},
        {far_cell, 196.34, -5.0, 2, false},
        {far_cell, 196.34, -5.0, 3, false},
        {far_cell, 196.34, -5.0, 3, true},
    };
    for (const auto& c : cases) {
      input.camera = {c.x, c.y, c.z};
      input.range = c.range;
      input.fast = c.fast;
      const auto [rebuilt, _] = mesh.prepare(input);
      (void)_;
      if (!rebuilt) { std::cerr << "expected rebuild\n"; return 8; }
      Mesh fresh;
      (void)fresh.prepare(input);
      if (!vertices_equal(mesh.vertices, fresh.vertices)) { std::cerr << "fresh mismatch\n"; return 9; }
      const auto [rebuilt2, _2] = mesh.prepare(input);
      (void)_2;
      if (rebuilt2) { std::cerr << "unexpected second rebuild\n"; return 10; }
    }
    input.camera = {1.0, 101.0, 1.0};
    input.time = 0;
    input.partial_tick = 0.0;
    if (!mesh.prepare(input).first) { std::cerr << "expected rebuild reset\n"; return 11; }
    if (mesh.prepare(input).first) { std::cerr << "unexpected rebuild after reset\n"; return 12; }
    input.time = kSnapCells * 400;
    if (!mesh.prepare(input).first) { std::cerr << "expected drift rebuild\n"; return 13; }
    Mesh reloaded;
    Texture empty{1, 1, std::vector<bool>{false}};
    input.texture = &empty;
    if (!reloaded.prepare(input).first) { std::cerr << "expected reloaded rebuild\n"; return 14; }
    if (!reloaded.vertices.empty()) { std::cerr << "expected empty vertices\n"; return 15; }
    if (reloaded.prepare(input).first) { std::cerr << "unexpected reloaded rebuild\n"; return 16; }
  }

  // a_snap_cell_of_motion_keeps_the_mesh_at_the_same_world_cells
  {
    Texture texture{8, 8, std::vector<bool>(64)};
    for (int i = 0; i < 64; ++i) texture.cells[static_cast<std::size_t>(i)] = (i % 3 != 0);
    Input input{};
    input.texture = &texture;
    input.uv = {0.5F, 0.5F};
    input.camera = {1.0, 100.0, 1.0};
    input.time = 0;
    input.partial_tick = 0.0;
    input.range = 2;
    input.fast = false;
    input.color = {1.0F, 1.0F, 1.0F, 1.0F};
    const double cell = static_cast<double>(kSnapCells) * 12.0;
    Mesh mesh;
    const auto [rebuilt, uniform0] = mesh.prepare(input);
    if (!rebuilt) { std::cerr << "snap: expected rebuild\n"; return 20; }
    if (static_cast<float>(input.camera[0]) + uniform0.offset[0] != 0.0F) {
      std::cerr << "snap: initial world cell mismatch\n"; return 21;
    }
    const double xs[] = {1.5, cell * 0.15, cell * 0.5, cell * 0.75, cell - 1.5};
    for (double x : xs) {
      input.camera[0] = x;
      const auto [r, u] = mesh.prepare(input);
      if (r) { std::cerr << "snap: rebuilt at " << x << '\n'; return 22; }
      if (static_cast<float>(input.camera[0]) + u.offset[0] != 0.0F) {
        std::cerr << "snap: world cell mismatch at " << x << '\n'; return 23;
      }
      float far = -1e30F;
      for (const auto& v : mesh.vertices) {
        far = std::max(far, v.pos[0] + u.offset[0]);
      }
      if (far < 32.0F) { std::cerr << "snap: clouds end too early " << far << '\n'; return 24; }
    }
    input.camera[0] = cell;
    const auto [r2, u2] = mesh.prepare(input);
    if (!r2) { std::cerr << "snap: expected rebuild at next cell\n"; return 25; }
    if (static_cast<float>(input.camera[0]) + u2.offset[0] != static_cast<float>(cell)) {
      std::cerr << "snap: next cell offset mismatch\n"; return 26;
    }
  }

  // only_inside_the_layer_does_the_mesh_follow_the_camera_between_snap_cells
  {
    Texture texture{8, 8, std::vector<bool>(64)};
    for (int i = 0; i < 64; ++i) texture.cells[static_cast<std::size_t>(i)] = (i % 3 != 0);
    Input input{};
    input.texture = &texture;
    input.uv = {0.5F, 0.5F};
    input.camera = {1.0, 101.0, 1.0};
    input.time = 0;
    input.partial_tick = 0.0;
    input.range = 2;
    input.fast = false;
    input.color = {1.0F, 1.0F, 1.0F, 1.0F};
    Mesh mesh;
    if (!mesh.prepare(input).first) { std::cerr << "inside: initial rebuild\n"; return 30; }
    const std::pair<double, double> below[] = {{11.9, 11.9}, {24.0, 12.0}, {35.5, 23.9}};
    for (const auto& [x, z] : below) {
      input.camera[0] = x;
      input.camera[2] = z;
      if (mesh.prepare(input).first) {
        std::cerr << "inside: rebuilt below layer at " << x << ',' << z << '\n'; return 31;
      }
    }
    input.camera[1] = 194.0;
    if (!mesh.prepare(input).first) { std::cerr << "inside: expected rebuild at layer\n"; return 32; }
    input.camera[0] = 12.0;
    if (!mesh.prepare(input).first) { std::cerr << "inside: expected rebuild in layer\n"; return 33; }
    input.camera[1] = 101.0;
    if (!mesh.prepare(input).first) { std::cerr << "inside: expected rebuild below again\n"; return 34; }
  }

  // settings_and_packed_alpha_gate_clouds
  {
    for (const char* mode : {"false", "fast", "true"}) {
      if (visible(mode, 1.0F) != (std::string_view(mode) != "false")) { std::cerr << "visible 1.0\n"; return 40; }
      if (visible(mode, 0.0F)) { std::cerr << "visible 0.0\n"; return 41; }
      if (visible(mode, 0.5F / 255.0F)) { std::cerr << "visible small\n"; return 42; }
    }
    if (!visible("fast", 1.0F / 255.0F)) { std::cerr << "visible threshold\n"; return 43; }
  }

  // fast_cells_are_flat_at_the_bottom_and_visible_from_both_sides
  {
    for (float bottom : {-10.0F, 0.0F, 10.0F}) {
      const auto [down, up] = flat_cell(-3.0F, 7.0F, bottom);
      const std::array<std::array<float, 3>, 4> expected_down = {{
          {{9.0F, bottom, 7.0F}}, {{9.0F, bottom, 19.0F}}, {{-3.0F, bottom, 19.0F}}, {{-3.0F, bottom, 7.0F}},
      }};
      if (down != expected_down) { std::cerr << "flat down mismatch\n"; return 50; }
      const std::array<std::array<float, 3>, 4> expected_up = {down[3], down[2], down[1], down[0]};
      if (up != expected_up) { std::cerr << "flat up mismatch\n"; return 51; }
      const auto check_quad = [&](const std::array<std::array<float, 3>, 4>& quad, float sign) -> bool {
        const auto a = quad[0];
        const auto b = quad[1];
        const auto c = quad[2];
        const auto n = cross3(sub3(b, a), sub3(c, a));
        return n[1] * sign > 0.0F;
      };
      if (!check_quad(down, -1.0F)) { std::cerr << "flat down winding\n"; return 52; }
      if (!check_quad(up, 1.0F)) { std::cerr << "flat up winding\n"; return 53; }
    }
  }

  // cells_are_nearest_first_and_unique
  {
    const auto cell_list = cells_vec(2);
    if (cell_list.empty() || cell_list[0] != std::pair<int,int>{0, 0}) { std::cerr << "cells origin\n"; return 60; }
    if (cell_list.size() != 13) { std::cerr << "cells size " << cell_list.size() << '\n'; return 61; }
    for (std::size_t i = 1; i < cell_list.size(); ++i) {
      const auto& a = cell_list[i - 1];
      const auto& b = cell_list[i];
      const int da = std::abs(a.first) + std::abs(a.second);
      const int db = std::abs(b.first) + std::abs(b.second);
      if (da > db) { std::cerr << "cells order\n"; return 62; }
    }
    std::set<std::pair<int, int>> unique(cell_list.begin(), cell_list.end());
    if (unique.size() != cell_list.size()) { std::cerr << "cells unique\n"; return 63; }
  }

  // only_camera_facing_exterior_faces
  {
    if (face_mask(2, 2, 10.0F, {true, true, true, true}) != static_cast<std::uint16_t>(1 | 4 | 16)) {
      std::cerr << "face mask 1\n"; return 70;
    }
    if (face_mask(-2, -2, -5.0F, {true, true, true, true}) != static_cast<std::uint16_t>(2 | 8 | 32)) {
      std::cerr << "face mask 2\n"; return 71;
    }
    if (face_mask(2, 2, 0.0F, {false, false, false, false}) != static_cast<std::uint16_t>(3)) {
      std::cerr << "face mask 3\n"; return 72;
    }
  }

  // cloud_distance_sets_the_radius
  {
    if (radius_cells(2) != 3) { std::cerr << "radius 2\n"; return 80; }
    if (radius_cells(12) != 16) { std::cerr << "radius 12\n"; return 81; }
    if (radius_cells(128) != 171) { std::cerr << "radius 128\n"; return 82; }
  }

  // connected_cells_have_no_exterior_walls
  {
    if (face_mask(2, 2, 10.0F, {false, false, false, false}) != static_cast<std::uint16_t>(1)) {
      std::cerr << "connected mask\n"; return 90;
    }
  }

  // nearby_cells_keep_inward_faces_for_camera_inside_clouds
  {
    if (face_mask(0, 0, 0.0F, {false, false, false, false}) != static_cast<std::uint16_t>(3 | (63u << 6))) {
      std::cerr << "nearby inward mask\n"; return 100;
    }
  }

  std::cout << "ok clouds_port\n";
  return 0;
}
