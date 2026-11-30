#include "facile/server/server.hpp"

#include <chrono>
#include <iostream>
#include <thread>

int main() {
  using namespace std::chrono_literals;
  facile::server::IntegratedServer::Config cfg;
  cfg.worker_threads = 2;
  cfg.max_ticks = 5;
  facile::server::IntegratedServer server(cfg);
  server.start();
  const auto deadline = std::chrono::steady_clock::now() + 120s;
  while (server.running() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(2ms);
  }
  server.stop();
  if (server.stats().ticks_executed != 5) {
    std::cerr << "expected 5 ticks, got " << server.stats().ticks_executed << "\n";
    return 1;
  }
  if (server.overworld().tick_count() != 5) {
    std::cerr << "expected level ticks 5, got " << server.overworld().tick_count() << "\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
