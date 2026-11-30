#include "facile/core/controller.hpp"
#include "facile/world/level.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  using namespace std::chrono_literals;
  facile::world::Level level("overworld");
  auto c = level.chunks().get_or_create({0, 0});
  c->set_block({0, 64, 0}, 7);
  if (level.chunks().get({0, 0})->get_block({0, 64, 0}) != 7) return 1;

  facile::core::Controller::Config cfg;
  cfg.worker_threads = 2;
  cfg.tick_interval = 5ms;
  cfg.max_ticks = 10;
  facile::core::Controller ctrl(cfg);
  std::atomic<int> reads{0};

  ctrl.start([&](std::uint64_t, facile::core::Controller& c0) {
    auto group = std::make_shared<facile::core::JobGroup>();
    for (int i = 1; i <= 8; ++i) {
      c0.submit_tracked(group, [&, i] {
        auto chunk = level.chunks().get_or_create({i, i});
        chunk->set_block({i, 64, i}, static_cast<facile::world::BlockStateId>(i + 1));
        auto got = level.chunks().get({0, 0});
        if (got && got->get_block({0, 64, 0}) == 7) reads.fetch_add(1);
      });
    }
    group->wait();
    level.tick();
  });

  const auto deadline = std::chrono::steady_clock::now() + 2s;
  while (ctrl.running() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(2ms);
  ctrl.stop();

  if (level.tick_count() != 10) { std::cerr << "tick count\n"; return 1; }
  if (level.chunks().size() < 2) { std::cerr << "chunks\n"; return 1; }
  if (reads.load() <= 0) { std::cerr << "reads\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
