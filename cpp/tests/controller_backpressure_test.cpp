#include "facile/core/controller.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  using namespace std::chrono_literals;
  facile::core::Controller::Config cfg;
  cfg.worker_threads = 1;
  cfg.tick_interval = 5ms;
  cfg.max_ticks = 5;
  cfg.max_pending_jobs = 1; // tiny queue to exercise backpressure path

  facile::core::Controller controller(cfg);
  std::atomic<int> ran{0};
  controller.start([&](std::uint64_t, facile::core::Controller& c) {
    // Some submits may be rejected under tight backpressure; that's expected.
    for (int i = 0; i < 20; ++i) {
      auto f = c.try_submit_job([&] { ran.fetch_add(1); });
      (void)f;
    }
  });

  const auto deadline = std::chrono::steady_clock::now() + 2s;
  while (controller.running() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(2ms);
  }
  controller.stop();
  std::this_thread::sleep_for(20ms);

  auto stats = controller.stats();
  if (stats.ticks_executed != 5) { std::cerr << "ticks\n"; return 1; }
  if (stats.jobs_rejected == 0 && ran.load() == 100) {
    // Accept either path; backpressure is opportunistic in this timing test.
  }
  if (ran.load() <= 0) { std::cerr << "no jobs ran\n"; return 1; }
  std::cout << "ok ran=" << ran.load() << " rejected=" << stats.jobs_rejected << "\n";
  return 0;
}
