#include "facile/core/controller.hpp"

#include <algorithm>

namespace facile::core {

std::size_t Controller::resolve_workers(std::size_t requested) {
  if (requested > 0) return requested;
  auto hc = std::thread::hardware_concurrency();
  if (hc <= 1) return 1;
  return static_cast<std::size_t>(hc - 1);
}

Controller::Controller(Config config)
    : config_(config), pool_(resolve_workers(config.worker_threads), config.max_pending_jobs) {}

Controller::~Controller() { stop(); }

void Controller::start(TickFn tick_fn) {
  bool expected = false;
  if (!running_.compare_exchange_strong(expected, true)) {
    return; // already running
  }
  stop_requested_.store(false, std::memory_order_release);
  controller_thread_ = std::thread([this, fn = std::move(tick_fn)]() mutable { loop(std::move(fn)); });
}

void Controller::start_phased(TickPhases phases) {
  start([ph = std::move(phases)](std::uint64_t tick_index, Controller& c) mutable {
    if (ph.pre_tick) ph.pre_tick(tick_index, c);
    if (ph.simulate) ph.simulate(tick_index, c);
    if (ph.post_simulate) ph.post_simulate(tick_index, c);
    if (ph.extract) ph.extract(tick_index, c);
  });
}

void Controller::stop() {
  stop_requested_.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(pause_mu_);
    paused_.store(false, std::memory_order_release);
  }
  pause_cv_.notify_all();
  if (controller_thread_.joinable()) {
    controller_thread_.join();
  }
  running_.store(false, std::memory_order_release);
  pool_.stop();
}

void Controller::set_paused(bool paused) {
  {
    std::lock_guard<std::mutex> lock(pause_mu_);
    paused_.store(paused, std::memory_order_release);
  }
  pause_cv_.notify_all();
}

void Controller::loop(TickFn tick_fn) {
  using clock = std::chrono::steady_clock;
  auto next = clock::now();
  while (!stop_requested_.load(std::memory_order_acquire)) {
    if (paused_.load(std::memory_order_acquire)) {
      std::unique_lock<std::mutex> lock(pause_mu_);
      pause_cv_.wait_for(lock, std::chrono::milliseconds(10), [this]() {
        return stop_requested_.load(std::memory_order_acquire) ||
               !paused_.load(std::memory_order_acquire);
      });
      next = clock::now();
      continue;
    }
    if (config_.max_ticks > 0 && tick_.load(std::memory_order_relaxed) >= config_.max_ticks) {
      break;
    }
    const auto now = clock::now();
    if (now < next) {
      std::this_thread::sleep_until(std::min(next, now + std::chrono::milliseconds(5)));
      if (stop_requested_.load(std::memory_order_acquire)) break;
      continue;
    }

    const auto idx = tick_.fetch_add(1, std::memory_order_acq_rel);
    const auto tick_start = clock::now();
    if (tick_fn) {
      tick_fn(idx, *this);
    }
    const auto tick_us = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - tick_start).count());
    {
      std::lock_guard<std::mutex> lock(stats_mu_);
      stats_ticks_++;
      stats_last_tick_us_ = tick_us;
      if (tick_us > stats_max_tick_us_) stats_max_tick_us_ = tick_us;
    }

    next += config_.tick_interval;
    // Prevent spiral of death if we fall far behind.
    if (clock::now() > next + config_.tick_interval * 5) {
      next = clock::now();
    }
  }
  running_.store(false, std::memory_order_release);
}

Controller::Stats Controller::stats() const {
  Stats s;
  {
    std::lock_guard<std::mutex> lock(stats_mu_);
    s.ticks_executed = stats_ticks_;
    s.last_tick_us = stats_last_tick_us_;
    s.max_tick_us = stats_max_tick_us_;
  }
  s.jobs_submitted = stats_jobs_.load(std::memory_order_relaxed);
  s.jobs_rejected = stats_jobs_rejected_.load(std::memory_order_relaxed);
  s.pending_jobs = pool_.queue().size();
  return s;
}

} // namespace facile::core
