#pragma once

#include "facile/core/terrain_vertex.hpp"
#include "facile/core/vec3.hpp"
#include "facile/world/chunk.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace facile::server {

// Authoritative simulation-facing types. Values crossing the snapshot boundary
// are plain data and must remain immutable once published.
struct InputState {
  double forward = 0.0;
  double strafe = 0.0;
  bool jump = false;
  bool sprint = false;
  float yaw = 0.0F;
  float pitch = 0.0F;
};

struct SimCommand {
  std::uint64_t sequence = 0;
  InputState input{};
};

struct PlayerPose {
  facile::core::Vec3 position{0.0, 64.0, 0.0};
  facile::core::Vec3 velocity{};
  float yaw = 0.0F;
  float pitch = 0.0F;
  bool on_ground = true;
};

struct ChunkArtifact {
  std::int32_t x = 0;
  std::int32_t z = 0;
  std::uint64_t hash = 0;
  std::uint32_t revision = 0;
  std::int32_t min_height = 0;
  std::int32_t max_height = 0;
  double average_height = 0.0;
  std::uint32_t mesh_vertices = 0;
  std::uint64_t mesh_hash = 0;
  std::vector<facile::core::TerrainVertex> mesh;
};

struct ChunkSnapshot {
  std::int32_t x = 0;
  std::int32_t z = 0;
  std::uint64_t hash = 0;
  std::uint32_t revision = 0;
  std::int32_t min_height = 0;
  std::int32_t max_height = 0;
  double average_height = 0.0;
  std::uint32_t mesh_vertices = 0;
  std::uint64_t mesh_hash = 0;
  std::vector<facile::core::TerrainVertex> mesh;
};

struct WorldSnapshot {
  std::uint64_t tick = 0;
  double game_time = 0.0;
  PlayerPose player{};
  std::vector<ChunkSnapshot> chunks;
  std::uint64_t state_hash = 0;
};

namespace detail {

inline constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

[[nodiscard]] inline std::uint64_t mix64(std::uint64_t hash, std::uint64_t value) {
  for (int i = 0; i < 8; ++i) {
    hash ^= value & 0xFFULL;
    hash *= kFnvPrime;
    value >>= 8;
  }
  return hash;
}

[[nodiscard]] inline std::uint64_t hash_double(double value) {
  return std::bit_cast<std::uint64_t>(value);
}

[[nodiscard]] inline std::uint64_t hash_i32(std::int32_t value) {
  return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value));
}

} // namespace detail

[[nodiscard]] inline std::uint64_t chunk_hash(std::int64_t seed, std::int32_t x, std::int32_t z,
                                              std::uint32_t revision) {
  std::uint64_t hash = detail::kFnvOffset;
  hash = detail::mix64(hash, static_cast<std::uint64_t>(seed));
  hash = detail::mix64(hash, detail::hash_i32(x));
  hash = detail::mix64(hash, detail::hash_i32(z));
  hash = detail::mix64(hash, static_cast<std::uint64_t>(revision));
  return hash;
}

[[nodiscard]] inline std::uint64_t pose_hash(const PlayerPose& pose) {
  std::uint64_t hash = detail::kFnvOffset;
  hash = detail::mix64(hash, detail::hash_double(pose.position.x));
  hash = detail::mix64(hash, detail::hash_double(pose.position.y));
  hash = detail::mix64(hash, detail::hash_double(pose.position.z));
  hash = detail::mix64(hash, detail::hash_double(pose.velocity.x));
  hash = detail::mix64(hash, detail::hash_double(pose.velocity.y));
  hash = detail::mix64(hash, detail::hash_double(pose.velocity.z));
  hash = detail::mix64(hash, std::bit_cast<std::uint32_t>(pose.yaw));
  hash = detail::mix64(hash, std::bit_cast<std::uint32_t>(pose.pitch));
  hash = detail::mix64(hash, pose.on_ground ? 1ULL : 0ULL);
  return hash;
}

// Small deterministic local controller used by the vertical slice. Real player
// physics will replace this once the block/entity tick systems are ported; the
// threading contract (commands in, immutable pose out) stays the same.
class LocalPlayer {
public:
  explicit LocalPlayer(facile::core::Vec3 spawn = {0.0, 64.0, 0.0}) { pose_.position = spawn; }

  void apply(const InputState& input, double dt) {
    pose_.yaw = input.yaw;
    pose_.pitch = input.pitch;
    double wx = input.strafe;
    double wz = input.forward;
    const double length = std::sqrt(wx * wx + wz * wz);
    if (length > 1.0) {
      wx /= length;
      wz /= length;
    }

    const double c = std::cos(static_cast<double>(pose_.yaw));
    const double s = std::sin(static_cast<double>(pose_.yaw));
    const double dx = wx * c - wz * s;
    const double dz = wx * s + wz * c;

    const double kAcceleration = input.sprint ? 36.0 : 24.0;
    constexpr double kGravity = 28.0;
    constexpr double kJumpSpeed = 8.0;
    constexpr double kDamping = 0.82;
    constexpr double kGroundY = 64.0;

    pose_.velocity.x += dx * kAcceleration * dt;
    pose_.velocity.z += dz * kAcceleration * dt;
    pose_.velocity.y -= kGravity * dt;
    if (input.jump && pose_.on_ground)
      pose_.velocity.y = kJumpSpeed;

    pose_.position = pose_.position + pose_.velocity * dt;
    if (pose_.position.y <= kGroundY) {
      pose_.position.y = kGroundY;
      pose_.velocity.y = 0.0;
      pose_.on_ground = true;
    } else {
      pose_.on_ground = false;
    }

    pose_.velocity.x *= kDamping;
    pose_.velocity.z *= kDamping;
  }

  [[nodiscard]] const PlayerPose& pose() const { return pose_; }
  [[nodiscard]] std::uint64_t hash() const { return pose_hash(pose_); }

private:
  PlayerPose pose_;
};

} // namespace facile::server
