#include "facile/renderer/camera.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>

namespace cam = facile::renderer::camera;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL: " #cond " at " << __LINE__ << "\n"; ++failures; } } while(0)
#define CHECK_EQ(a,b) do { auto _a=(a); auto _b=(b); if (!(_a == _b)) { std::cerr << "FAIL: " #a " == " #b " at " << __LINE__ << "\n"; ++failures; } } while(0)

static bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) < eps; }
static bool near_d(double a, double b, double eps = 1e-4) { return std::fabs(a - b) < eps; }

static void near_plane_bounds_sit_half_a_near_distance_ahead_of_the_eye() {
  // Facing +Z (yaw 0): the zero-to-one culling projection puts NDC
  // z = -1 at -far * near / (2 far - near) in front of the camera.
  float far = 512.0f;
  auto [min, max] = cam::near_plane_bounds(70.0f, 1600.0f, 900.0f, 0.0f, 0.0f, far);
  double depth = static_cast<double>(far * 0.05f / (2.0f * far - 0.05f));
  CHECK(near_d(min[2], depth, 1e-4) && near_d(max[2], depth, 1e-4));
  double half_height = depth * std::tan(35.0 * 3.14159265358979323846 / 180.0);
  CHECK(near_d(max[1], half_height, 1e-4) && near_d(min[1], -half_height, 1e-4));
  double half_width = half_height * 1600.0 / 900.0;
  CHECK(near_d(max[0], half_width, 1e-3) && near_d(min[0], -half_width, 1e-3));
}

static void the_cloak_trails_the_player() {
  cam::AvatarBob a{};
  a.tick({0.0, 64.0, 0.0});
  CHECK(a.cloak == (std::array<double,3>{0.0, 64.0, 0.0}));
  CHECK(a.cloak_o == (std::array<double,3>{0.0, 64.0, 0.0}));
  a.tick({0.0, 64.0, 1.0});
  CHECK(a.cloak == (std::array<double,3>{0.0, 64.0, 0.25}));
  auto cape = a.cape(1.0f, {0.0, 64.0, 1.0}, 0.0f, 0.0f);
  CHECK_EQ(cape[0], 0.0f);
  CHECK_EQ(cape[1], 75.0f);
  CHECK_EQ(cape[2], 0.0f);
  // Falling lifts the flap, at most 32 degrees.
  CHECK_EQ(a.cape(1.0f, {0.0, 60.0, 0.25}, 0.0f, 0.0f)[0], 32.0f);
  // Gliding takes the lean away.
  CHECK_EQ(a.cape(1.0f, {0.0, 64.0, 1.0}, 0.0f, 1.0f)[1], 0.0f);
}

static void depth_far_covers_the_cloud_range() {
  CHECK_EQ(cam::depth_far(2, 128), 2048.0f);
  CHECK_EQ(cam::depth_far(32, 2), 2048.0f);
  CHECK_EQ(cam::depth_far(12, 12), 768.0f);
}

static float vec3_len(cam::GlmVec3 v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
static cam::GlmVec3 sub(cam::GlmVec3 a, cam::GlmVec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }

static void view_keeps_yaw_at_vertical_pitch_limits() {
  for (float yaw : {0.0f, 45.0f, 90.0f, 180.0f, -90.0f, 360.0f}) {
    for (float pitch : {-90.0f, -89.999f, 0.0f, 89.999f, 90.0f}) {
      auto view = cam::view_matrix(yaw, pitch);
      cam::Camera camera{};
      camera.set_rotation(yaw, pitch);
      std::array<std::pair<std::array<float,3>, cam::GlmVec3>, 3> cases{{
          {camera.forwards, {0.0f, 0.0f, 1.0f}}, // -Z in view? wait
      }};
      // Rust: (camera.forwards, -glam::Vec3::Z), (camera.up, glam::Vec3::Y), (camera.left, -glam::Vec3::X)
      auto got_f = view.transform_vector3({camera.forwards[0], camera.forwards[1], camera.forwards[2]});
      auto got_u = view.transform_vector3({camera.up[0], camera.up[1], camera.up[2]});
      auto got_l = view.transform_vector3({camera.left[0], camera.left[1], camera.left[2]});
      CHECK(vec3_len(sub(got_f, {0.0f,0.0f,-1.0f})) < 1e-5f);
      CHECK(vec3_len(sub(got_u, {0.0f,1.0f,0.0f})) < 1e-5f);
      CHECK(vec3_len(sub(got_l, {-1.0f,0.0f,0.0f})) < 1e-5f);
    }
  }
}

static void camera_eases_eye_height_and_fov() {
  cam::Camera camera{};
  camera.tick(std::optional<float>(1.62f), 1.0f);
  CHECK_EQ(camera.eye_height, 0.81f);
  CHECK_EQ(camera.fov_modifier, 0.5f);
  camera.tick(std::nullopt, 1.0f);
  CHECK_EQ(camera.eye_height, 0.81f);
  CHECK_EQ(camera.fov_modifier, 0.75f);
}

static void rotation_faces_south_at_zero_yaw() {
  cam::Camera camera{};
  camera.set_rotation(0.0f, 0.0f);
  CHECK(std::fabs(camera.forwards[2] - 1.0f) < 1e-6f);
  camera.set_rotation(90.0f, 0.0f);
  CHECK(std::fabs(camera.forwards[0] + 1.0f) < 1e-6f);
}

static void detached_camera_backs_off_until_blocked() {
  cam::CameraEntity entity{};
  entity.position = {0.0,0.0,0.0};
  entity.previous = {0.0,0.0,0.0};
  entity.eye_height = 1.62f;
  cam::Camera camera{};
  camera.align_with_entity(entity, 1.0f, cam::CameraType::ThirdPersonBack,
    [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::nullopt; });
  CHECK(std::fabs(camera.position[2] + 4.0) < 1e-6);
  camera.align_with_entity(entity, 1.0f, cam::CameraType::ThirdPersonBack,
    [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::array<double,3>{0.0,0.0,-1.0}; });
  CHECK(camera.position[2] > -1.1 && camera.position[2] < -0.9);
}

static void detached_distance_override_keeps_collision_clipping() {
  cam::CameraEntity entity{};
  entity.position = {0.0,0.0,0.0};
  entity.previous = {0.0,0.0,0.0};
  entity.eye_height = 1.62f;
  entity.living = cam::LivingCamera{2.0f, 3.0, std::nullopt, std::nullopt};
  entity.mount = std::pair<float,double>{3.0f, 4.0};
  for (auto kind : {cam::CameraType::ThirdPersonBack, cam::CameraType::ThirdPersonFront}) {
    cam::Camera camera{};
    int calls = 0;
    int rays = 0;
    double z = cam::is_mirrored(kind) ? 1.0 : -1.0;
    camera.align_with_entity_distance(entity, 1.0f, kind,
      [&](float distance) { CHECK_EQ(distance, 12.0f); return 8.0f; },
      [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::nullopt; });
    CHECK(std::fabs(camera.position[2] - z * 8.0) < 1e-5);
    camera.align_with_entity_distance(entity, 1.0f, kind,
      [&](float distance) { calls += 1; CHECK_EQ(distance, 12.0f); return 8.0f; },
      [&](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { rays += 1; return std::array<double,3>{0.0,0.0,z}; });
    CHECK(calls == 1 && rays == 8);
    CHECK(std::fabs(camera.position[2] - z) < 0.2);
  }
}

static void detached_distance_rejects_invalid_values_and_accepts_zero() {
  cam::CameraEntity entity{};
  entity.position = {0.0,0.0,0.0};
  entity.previous = {0.0,0.0,0.0};
  entity.eye_height = 1.62f;
  for (float distance : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0f, 1025.0f}) {
    cam::Camera camera{};
    camera.align_with_entity_distance(entity, 1.0f, cam::CameraType::ThirdPersonBack,
      [distance](float) { return distance; },
      [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::nullopt; });
    CHECK(std::fabs(camera.position[2] + 4.0) < 1e-6);
  }
  {
    cam::Camera camera{};
    camera.align_with_entity_distance(entity, 1.0f, cam::CameraType::ThirdPersonBack,
      [](float) { return 0.0f; },
      [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::nullopt; });
    CHECK(camera.position == camera.eye);
  }
  {
    cam::Camera camera{};
    bool called = false;
    camera.align_with_entity_distance(entity, 1.0f, cam::CameraType::FirstPerson,
      [&](float) { called = true; return 0.0f; },
      [](std::array<double,3>, std::array<double,3>) -> std::optional<std::array<double,3>> { return std::nullopt; });
    CHECK(!called);
    CHECK(camera.position == camera.eye);
  }
}

static void fov_modifier_combines_speed_flight_and_bow() {
  cam::FovPlayer p{};
  p.flying = false;
  p.walking_speed = 0.1f;
  p.movement_speed = 0.13;
  p.using_item = std::nullopt;
  CHECK_EQ(cam::field_of_view_modifier(p, true, 1.0f), (0.13f / 0.1f + 1.0f) / 2.0f);
  CHECK_EQ(cam::field_of_view_modifier(p, true, 0.0f), 1.0f);
  p.using_item = std::pair<cam::UseItem, int>{cam::UseItem::Spyglass, 3};
  CHECK_EQ(cam::field_of_view_modifier(p, true, 1.0f), 0.1f);
  CHECK(cam::field_of_view_modifier(p, false, 1.0f) != 0.1f);
}

int main() {
  near_plane_bounds_sit_half_a_near_distance_ahead_of_the_eye();
  the_cloak_trails_the_player();
  depth_far_covers_the_cloud_range();
  view_keeps_yaw_at_vertical_pitch_limits();
  camera_eases_eye_height_and_fov();
  rotation_faces_south_at_zero_yaw();
  detached_camera_backs_off_until_blocked();
  detached_distance_override_keeps_collision_clipping();
  detached_distance_rejects_invalid_values_and_accepts_zero();
  fov_modifier_combines_speed_flight_and_bow();
  if (failures != 0) {
    std::cerr << failures << " failures\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
