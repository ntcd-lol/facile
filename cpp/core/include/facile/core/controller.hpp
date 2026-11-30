#pragma once

#include "facile/core/job_system.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace facile::core {

// Controller core: orchestrates tick/frame scheduling and dispatches work to workers.
// This is a bootstrap prototype for "full multithreading with one core acting as a controller".
class Controller {
public:
  struct Config {
    std::size_t worker_threads = 0; // 0 => hardware_concurrency-1 (min 1)
    std::chrono::milliseconds tick_interval{50}; // 20 TPS default
    std::uint64_t max_ticks = 0; // 0 => run until stop()
    std::size_t max_pending_jobs = 0; // 0 = unlimited (backpressure off)
  };

  struct Stats {
    std::uint64_t ticks_executed = 0;
    std::uint64_t jobs_submitted = 0;
    std::uint64_t jobs_rejected = 0;
    std::uint64_t last_tick_us = 0;
    std::uint64_t max_tick_us = 0;
    std::size_t pending_jobs = 0;
  };

  using TickFn = std::function<void(std::uint64_t tick_index, Controller&)>;
  // Optional phased tick hooks (prototype for sim/extract barriers under controller orchestration).
  struct TickPhases {
    TickFn pre_tick;         // input/network ingest, scheduling decisions
    TickFn simulate;         // authoritative simulation step (single-player server thread role)
    TickFn post_simulate;    // integrate results, enqueue derived jobs
    TickFn extract;          // produce render/audio snapshot handoff
  };

  explicit Controller(Config config = {});
  ~Controller();

  Controller(const Controller&) = delete;
  Controller& operator=(const Controller&) = delete;

  // Start controller thread (idempotent if already running).
  void start(TickFn tick_fn);
  void start_phased(TickPhases phases);
  // Request stop and join controller/worker threads.
  void stop();

  // Pause/resume tick execution. While paused the controller thread stays alive
  // but does not advance ticks (single-player pause parity).
  void set_paused(bool paused);
  [[nodiscard]] bool paused() const { return paused_.load(std::memory_order_acquire); }

  // Submit background work to worker pool (safe to call from tick or external threads).
  template <class F>
  auto submit_job(F&& fn) {
    stats_jobs_.fetch_add(1, std::memory_order_relaxed);
    return pool_.submit(std::forward<F>(fn));
  }

  template <class F>
  auto try_submit_job(F&& fn) {
    auto fut = pool_.try_submit(std::forward<F>(fn));
    if (fut) stats_jobs_.fetch_add(1, std::memory_order_relaxed);
    else stats_jobs_rejected_.fetch_add(1, std::memory_order_relaxed);
    return fut;
  }

  template <class F>
  auto submit_tracked(const std::shared_ptr<JobGroup>& group, F&& fn) {
    stats_jobs_.fetch_add(1, std::memory_order_relaxed);
    return pool_.submit_tracked(group, std::forward<F>(fn));
  }

  [[nodiscard]] bool running() const { return running_.load(std::memory_order_acquire); }
  [[nodiscard]] std::uint64_t current_tick() const { return tick_.load(std::memory_order_acquire); }
  [[nodiscard]] Stats stats() const;

  WorkerPool& workers() { return pool_; }

private:
  void loop(TickFn tick_fn);
  static std::size_t resolve_workers(std::size_t requested);

  Config config_;
  WorkerPool pool_;
  std::thread controller_thread_;
  std::atomic<bool> running_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> paused_{false};
  std::mutex pause_mu_;
  std::condition_variable pause_cv_;
  std::atomic<std::uint64_t> tick_{0};
  std::atomic<std::uint64_t> stats_jobs_{0};
  std::atomic<std::uint64_t> stats_jobs_rejected_{0};
  mutable std::mutex stats_mu_;
  std::uint64_t stats_ticks_ = 0;
  std::uint64_t stats_last_tick_us_ = 0;
  std::uint64_t stats_max_tick_us_ = 0;
};

} // namespace facile::core
