#pragma once

#include "facile/core/controller.hpp"
#include "facile/core/message_queue.hpp"
#include "facile/core/snapshot.hpp"
#include "facile/server/simulation.hpp"
#include "facile/world/generation.hpp"
#include "facile/world/level.hpp"
#include "facile/world/world.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace facile::server {

// Single-player simulation thread. A controller core owns the four tick phases:
// input ingest, worker-scheduled artifact generation, authoritative commit and
// immutable snapshot publication. Presentation never mutates this state.
class IntegratedServer {
public:
  struct Config {
    std::size_t worker_threads = 0;              // 0 => auto
    std::uint64_t max_ticks = 0;                 // 0 => run until stop()
    std::chrono::milliseconds tick_interval{50}; // 20 TPS by default
    std::int64_t seed = 1;
    std::int32_t view_distance = 2;         // chunk radius used by the vertical slice
    std::size_t max_pending_commands = 256; // 0 => unbounded
  };

  using SnapshotPtr = std::shared_ptr<const WorldSnapshot>;

  explicit IntegratedServer(Config config = {});
  ~IntegratedServer();

  void start();
  void stop();
  void set_paused(bool paused) { controller_.set_paused(paused); }

  [[nodiscard]] bool running() const { return controller_.running(); }
  [[nodiscard]] bool paused() const { return controller_.paused(); }
  [[nodiscard]] std::uint64_t ticks() const { return controller_.current_tick(); }
  [[nodiscard]] facile::core::Controller::Stats stats() const { return controller_.stats(); }

  facile::world::World& world() { return world_; }
  facile::world::Level& overworld() { return overworld_; }
  [[nodiscard]] const facile::world::Level& overworld() const { return overworld_; }

  [[nodiscard]] facile::core::MessageQueue<SimCommand>& commands() { return commands_; }
  [[nodiscard]] facile::core::SnapshotBuffer<WorldSnapshot>& snapshots() { return snapshots_; }
  [[nodiscard]] SnapshotPtr latest_snapshot() { return snapshots_.latest(); }
  [[nodiscard]] LocalPlayer& player() { return player_; }
  [[nodiscard]] const LocalPlayer& player() const { return player_; }
  [[nodiscard]] std::uint64_t state_hash() const {
    return state_hash_.load(std::memory_order_acquire);
  }
  [[nodiscard]] std::uint64_t commands_drained() const {
    return commands_drained_.load(std::memory_order_relaxed);
  }

private:
  struct GeneratedResult {
    ChunkArtifact artifact;
    facile::world::Chunk chunk;
    facile::world::ChunkMesh mesh;
    bool generated = false;
  };

  struct PendingArtifact {
    facile::core::ChunkPos pos;
    std::size_t index = 0;
    std::shared_ptr<GeneratedResult> result;
  };

  void initialize_chunks();

  Config config_;
  facile::world::World world_;
  facile::world::Level overworld_{"overworld"};
  facile::world::OverworldGenerator generator_;
  facile::core::Controller controller_;
  facile::core::MessageQueue<SimCommand> commands_;
  facile::core::SnapshotBuffer<WorldSnapshot> snapshots_;
  LocalPlayer player_;
  std::vector<facile::core::ChunkPos> loaded_chunks_;
  std::vector<PendingArtifact> pending_artifacts_;
  std::vector<ChunkArtifact> committed_artifacts_;
  std::shared_ptr<const std::vector<ChunkArtifact>> previous_artifacts_;
  InputState input_{};
  std::uint64_t last_command_sequence_ = 0;
  std::atomic<std::uint64_t> commands_drained_{0};
  double game_time_ = 0.0;
  std::atomic<std::uint64_t> state_hash_{0};
  std::atomic<bool> started_{false};
};

} // namespace facile::server
