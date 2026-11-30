#include "facile/client/client.hpp"
#include "facile/core/controller.hpp"
#include "facile/platform/platform.hpp"
#include "facile/protocol/protocol.hpp"
#include "facile/world/world.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  using namespace std::chrono_literals;

  // World/protocol/platform/client scaffold sanity.
  facile::world::World world;
  if (world.status() != "scaffold") return 1;
  if (facile::protocol::kProtocolVersion != 777) return 1;
  if (std::string_view(facile::protocol::state_name(facile::protocol::ConnectionState::Play)) != "play") {
    return 1;
  }
  if (facile::platform::hardware_concurrency() == 0) return 1;
  facile::client::Client client;
  if (client.status() != "scaffold") return 1;

  // Phased controller + tracked job barrier prototype.
  facile::core::Controller::Config cfg;
  cfg.worker_threads = 2;
  cfg.tick_interval = 5ms;
  cfg.max_ticks = 5;
  facile::core::Controller controller(cfg);

  std::atomic<int> pre{0}, sim{0}, post{0}, extract{0}, jobs{0};
  facile::core::Controller::TickPhases phases;
  phases.pre_tick = [&](std::uint64_t, facile::core::Controller&) { pre.fetch_add(1); };
  phases.simulate = [&](std::uint64_t, facile::core::Controller& c) {
    sim.fetch_add(1);
    auto group = std::make_shared<facile::core::JobGroup>();
    for (int i = 0; i < 4; ++i) {
      c.submit_tracked(group, [&] { jobs.fetch_add(1); });
    }
    group->wait(); // barrier: simulation phase waits for its parallel work this tick
  };
  phases.post_simulate = [&](std::uint64_t, facile::core::Controller&) { post.fetch_add(1); };
  phases.extract = [&](std::uint64_t, facile::core::Controller&) { extract.fetch_add(1); };

  controller.start_phased(std::move(phases));
  const auto deadline = std::chrono::steady_clock::now() + 2s;
  while (controller.running() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(2ms);
  }
  controller.stop();

  if (pre != 5 || sim != 5 || post != 5 || extract != 5) {
    std::cerr << "phase counts mismatch\n";
    return 1;
  }
  if (jobs != 20) {
    std::cerr << "expected 20 jobs, got " << jobs.load() << "\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
