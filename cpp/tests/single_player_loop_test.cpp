#include "facile/server/server.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>

namespace {

struct RunResult {
  std::uint64_t ticks = 0;
  std::uint64_t jobs = 0;
  std::uint64_t snapshots = 0;
  std::uint64_t commands = 0;
  std::uint64_t snapshot_tick = 0;
  std::uint64_t state_hash = 0;
  std::size_t chunks = 0;
  std::int32_t min_height = 0;
  std::uint32_t mesh_vertices = 0;
  bool monotonic = false;
  bool stopped = false;
};

RunResult run(std::size_t workers) {
  using namespace std::chrono_literals;

  facile::server::IntegratedServer::Config config;
  config.seed = 42;
  config.worker_threads = workers;
  config.max_ticks = 120;
  config.tick_interval = 1ms;
  config.view_distance = 1;
  config.max_pending_commands = 256;

  facile::server::IntegratedServer server(config);
  for (std::uint64_t i = 1; i <= config.max_ticks; ++i) {
    facile::server::SimCommand command;
    command.sequence = i;
    if (i % 3 == 0) command.input.forward = 1.0;
    if (i % 5 == 0) command.input.strafe = 0.5;
    command.input.jump = i % 11 == 0;
    if (!server.commands().try_push(std::move(command))) return {};
  }

  server.start();
  std::uint64_t last_generation = 0;
  std::uint64_t last_tick = 0;
  bool monotonic = true;
  const auto deadline = std::chrono::steady_clock::now() + 900s;
  while (server.running() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(1ms);
    const auto snapshot = server.latest_snapshot();
    if (!snapshot) continue;
    const std::uint64_t generation = server.snapshots().generation();
    if (generation < last_generation || snapshot->tick < last_tick) monotonic = false;
    last_generation = generation;
    last_tick = snapshot->tick;
  }
  const bool timed_out = std::chrono::steady_clock::now() >= deadline;
  server.stop();

  RunResult result;
  result.stopped = !timed_out;
  const auto stats = server.stats();
  result.ticks = stats.ticks_executed;
  result.jobs = stats.jobs_submitted;
  result.snapshots = server.snapshots().generation();
  result.commands = server.commands_drained();
  result.monotonic = monotonic;
  result.stopped = !server.running();
  const auto snapshot = server.latest_snapshot();
  if (snapshot) {
    result.snapshot_tick = snapshot->tick;
    result.state_hash = snapshot->state_hash;
    result.chunks = snapshot->chunks.size();
    if (!snapshot->chunks.empty()) {
      result.min_height = snapshot->chunks.front().min_height;
      result.mesh_vertices = snapshot->chunks.front().mesh_vertices;
    }
  }
  return result;
}

} // namespace

int main() {
  const RunResult single = run(1);
  const RunResult parallel = run(4);

  if (single.ticks != 120 || parallel.ticks != 120) {
    std::cerr << "tick mismatch: " << single.ticks << " / " << parallel.ticks << "\n";
    return 1;
  }
  if (single.snapshots != 120 || parallel.snapshots != 120) {
    std::cerr << "snapshot mismatch: " << single.snapshots << " / " << parallel.snapshots << "\n";
    return 2;
  }
  if (single.jobs != 120 * 9 || parallel.jobs != 120 * 9) {
    std::cerr << "job mismatch: " << single.jobs << " / " << parallel.jobs << "\n";
    return 3;
  }
  if (single.commands != 120 || parallel.commands != 120) {
    std::cerr << "command mismatch: " << single.commands << " / " << parallel.commands << "\n";
    return 4;
  }
  if (single.chunks != 9 || parallel.chunks != 9 || single.snapshot_tick != 120 ||
      parallel.snapshot_tick != 120) {
    std::cerr << "snapshot contents mismatch\n";
    return 5;
  }
  if (!single.monotonic || !parallel.monotonic || !single.stopped || !parallel.stopped) {
    std::cerr << "thread shutdown or ordering contract violated\n";
    return 6;
  }
  if (single.state_hash == 0 || single.state_hash != parallel.state_hash) {
    std::cerr << "worker count changed final state: " << single.state_hash << " / "
              << parallel.state_hash << "\n";
    return 7;
  }
  if (single.min_height != parallel.min_height || single.mesh_vertices == 0 ||
      single.mesh_vertices != parallel.mesh_vertices) {
    std::cerr << "generated chunk summary changed with worker count: single_h=" << single.min_height
              << " par_h=" << parallel.min_height << " single_v=" << single.mesh_vertices
              << " par_v=" << parallel.mesh_vertices << " single_hash=" << single.state_hash
              << " par_hash=" << parallel.state_hash << "\n";
    return 8;
  }

  std::cout << "ok hash=" << single.state_hash << " height=" << single.min_height << "\n";
  return 0;
}
