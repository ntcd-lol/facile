#include "facile/server/server.hpp"

namespace facile::server {

IntegratedServer::IntegratedServer(Config config)
    : config_(config),
      controller_([&] {
        facile::core::Controller::Config cc;
        cc.worker_threads = config.worker_threads;
        cc.max_ticks = config.max_ticks;
        return cc;
      }()) {}

IntegratedServer::~IntegratedServer() { stop(); }

void IntegratedServer::start() {
  bool expected = false;
  if (!started_.compare_exchange_strong(expected, true)) return;
  facile::core::Controller::TickPhases phases;
  phases.simulate = [this](std::uint64_t /*tick*/, facile::core::Controller& c) {
    // Controller-owned simulation phase: dispatch parallel chunk work, then tick level state.
    auto group = std::make_shared<facile::core::JobGroup>();
    overworld_.chunks().for_each([&](const facile::world::ChunkMap::ChunkPtr& chunk) {
      c.submit_tracked(group, [chunk] {
        // Future: block/entity/random ticks per chunk section.
        (void)chunk;
      });
    });
    group->wait();
    overworld_.tick();
  };
  controller_.start_phased(std::move(phases));
}

void IntegratedServer::stop() {
  controller_.stop();
  started_.store(false, std::memory_order_release);
}

} // namespace facile::server
