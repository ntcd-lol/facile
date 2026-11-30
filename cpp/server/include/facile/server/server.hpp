#pragma once

#include "facile/core/controller.hpp"
#include "facile/world/level.hpp"
#include "facile/world/world.hpp"

#include <atomic>
#include <cstdint>
#include <memory>

namespace facile::server {

// Bootstrap integrated-server scaffold for single-player: controller-driven authoritative ticks.
// Future: levels/dimensions, player/session state, command dispatch, persistence, networking bridge.
class IntegratedServer {
public:
  struct Config {
    std::size_t worker_threads = 0; // 0 => auto
    std::uint64_t max_ticks = 0;     // 0 => run until stop()
  };

  explicit IntegratedServer(Config config = {});
  ~IntegratedServer();

  void start();
  void stop();
  [[nodiscard]] bool running() const { return controller_.running(); }
  [[nodiscard]] std::uint64_t ticks() const { return controller_.current_tick(); }
  [[nodiscard]] facile::core::Controller::Stats stats() const { return controller_.stats(); }
  facile::world::World& world() { return world_; }
  facile::world::Level& overworld() { return overworld_; }
  [[nodiscard]] const facile::world::Level& overworld() const { return overworld_; }

private:
  Config config_;
  facile::world::World world_;
  facile::world::Level overworld_{"overworld"};
  facile::core::Controller controller_;
  std::atomic<bool> started_{false};
};

} // namespace facile::server
