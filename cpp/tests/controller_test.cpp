#include "facile/core/controller.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  using namespace std::chrono_literals;

  facile::core::Controller::Config cfg;
  cfg.worker_threads = 2;
  cfg.tick_interval = 10ms;
  cfg.max_ticks = 20;

  facile::core::Controller controller(cfg);
  std::atomic<int> tick_calls{0};
  std::atomic<int> job_results{0};

  controller.start([&](std::uint64_t /*tick*/, facile::core::Controller& c) {
    tick_calls.fetch_add(1, std::memory_order_relaxed);
    auto f = c.submit_job([&] {
      job_results.fetch_add(1, std::memory_order_relaxed);
      return 1;
    });
    (void)f;
  });

  // Wait for controller to finish max_ticks.
  const auto deadline = std::chrono::steady_clock::now() + 2s;
  while (controller.running() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(5ms);
  }
  controller.stop();

  // Allow submitted jobs to drain.
  std::this_thread::sleep_for(50ms);

  if (tick_calls.load() != 20) {
    std::cerr << "expected 20 tick calls, got " << tick_calls.load() << "\n";
    return 1;
  }
  if (controller.stats().ticks_executed != 20) {
    std::cerr << "unexpected stats ticks\n";
    return 1;
  }
  if (job_results.load() <= 0) {
    std::cerr << "expected some jobs executed\n";
    return 1;
  }
  std::cout << "ok ticks=" << tick_calls.load() << " jobs=" << job_results.load() << "\n";
  return 0;
}
