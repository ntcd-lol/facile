#include "facile/renderer/draw_list.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

bool near(float a, float b) { return std::abs(a - b) < 1.0e-5F; }

} // namespace

int main() {
  using facile::renderer::ChunkView;

  constexpr std::uint64_t kNearHash = 0x0102030405060708ULL;
  constexpr std::uint64_t kOtherHash = 0xAABBCCDDEEFF0011ULL;

  const std::vector<ChunkView> chunks{
      ChunkView{8, 0, 0xDEADBEEFULL}, // outside the view distance
      ChunkView{1, 0, kOtherHash},
      ChunkView{0, 0, kNearHash},
  };

  facile::renderer::Camera camera;
  camera.zoom = 32.0F;
  camera.view_distance = 128.0F;

  const auto list = facile::renderer::build_draw_list(chunks, camera, 1.0F);
  if (list.vertex_count() != 12) {
    std::cerr << "expected two visible chunk quads, got " << list.vertex_count() << " vertices\n";
    return 1;
  }

  const auto& first = list.vertices.front();
  const float expected_r = 0.18F + (static_cast<float>((kNearHash >> 8) & 0xFFU) / 255.0F) * 0.45F;
  const float expected_g = 0.20F + (static_cast<float>((kNearHash >> 16) & 0xFFU) / 255.0F) * 0.45F;
  const float expected_b = 0.28F + (static_cast<float>((kNearHash >> 24) & 0xFFU) / 255.0F) * 0.45F;
  if (!near(first.color[0], expected_r) || !near(first.color[1], expected_g) ||
      !near(first.color[2], expected_b)) {
    std::cerr << "nearest chunk color mismatch: got " << first.color[0] << "," << first.color[1]
              << "," << first.color[2] << " expected " << expected_r << "," << expected_g << ","
              << expected_b << "\n";
    return 2;
  }

  const auto elevated = chunks;
  std::vector<ChunkView> with_height{elevated};
  for (ChunkView& view : with_height) {
    view.average_height = 75.0F;
  }
  const auto green_list = facile::renderer::build_draw_list(with_height, camera, 1.0F);
  if (green_list.vertex_count() != list.vertex_count() ||
      !(green_list.vertices.front().color[1] > list.vertices.front().color[1])) {
    std::cerr << "generated height did not tint the nearest chunk\n";
    return 7;
  }

  const float first_quad_center_x =
      (list.vertices[0].position[0] + list.vertices[1].position[0]) * 0.5F;
  const float second_quad_center_x =
      (list.vertices[6].position[0] + list.vertices[7].position[0]) * 0.5F;
  if (!(first_quad_center_x < second_quad_center_x)) {
    std::cerr << "draw list is not ordered by distance\n";
    return 3;
  }

  const auto repeated = facile::renderer::build_draw_list(chunks, camera, 1.0F);
  if (repeated.vertex_count() != list.vertex_count())
    return 4;
  for (std::size_t i = 0; i < list.vertices.size(); ++i) {
    for (int j = 0; j < 2; ++j) {
      if (!near(list.vertices[i].position[j], repeated.vertices[i].position[j]))
        return 5;
    }
    for (int j = 0; j < 3; ++j) {
      if (!near(list.vertices[i].color[j], repeated.vertices[i].color[j]))
        return 6;
    }
  }

  {
    const auto quad = [](float y, float red) {
      std::vector<facile::core::TerrainVertex> mesh;
      const std::array<std::array<float, 3>, 6> points{{
          {{0.0F, y, 0.0F}},
          {{16.0F, y, 0.0F}},
          {{16.0F, y, 16.0F}},
          {{0.0F, y, 0.0F}},
          {{16.0F, y, 16.0F}},
          {{0.0F, y, 16.0F}},
      }};
      for (const auto& p : points) {
        mesh.push_back({p[0], p[1], p[2], red, 0.5F, 0.25F});
      }
      return mesh;
    };

    const auto mesh_a = quad(80.0F, 1.0F);
    const auto mesh_b = quad(60.0F, 0.1F);
    const std::vector<facile::renderer::ChunkView> terrain{
        {0, 0, 0, 80.0F,
         std::span<const facile::core::TerrainVertex>(mesh_a.data(), mesh_a.size())},
        {0, 1, 0, 60.0F,
         std::span<const facile::core::TerrainVertex>(mesh_b.data(), mesh_b.size())},
    };
    facile::renderer::Camera terrain_camera;
    terrain_camera.y = 64.0F;
    terrain_camera.view_distance = 192.0F;

    const auto list3d = facile::renderer::build_terrain_draw_list(terrain, terrain_camera, 1.0F);
    if (list3d.vertex_count() != 12) {
      std::cerr << "expected two terrain quads, got " << list3d.vertex_count() << " vertices\n";
      return 8;
    }
    // GPU projection path: vertices are world-space with shading applied.
    bool saw_high = false;
    bool saw_low = false;
    for (const auto& v : list3d.vertices) {
      if (v.position[1] > 70.0F) saw_high = true;
      if (v.position[1] < 70.0F) saw_low = true;
      if (v.color[0] < 0.0F || v.color[0] > 1.0F) return 9;
    }
    if (!saw_high || !saw_low) {
      std::cerr << "terrain world-space heights missing\n";
      return 10;
    }
  }

  std::cout << "ok vertices=" << list.vertex_count() << "\n";
  return 0;
}
