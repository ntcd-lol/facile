#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace facile::core {

// A simple thread-safe job queue with graceful shutdown.
// Intended as a building block for the controller-core scheduler.
class JobQueue {
public:
  explicit JobQueue(std::size_t max_pending = 0) : max_pending_(max_pending) {}
  ~JobQueue() { shutdown(); }

  JobQueue(const JobQueue&) = delete;
  JobQueue& operator=(const JobQueue&) = delete;

  void push(std::function<void()> job) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (stopped_) {
        throw std::runtime_error("push on stopped JobQueue");
      }
      jobs_.push_back(std::move(job));
    }
    cv_.notify_one();
  }

  // Returns false when queue is stopped or at capacity (max_pending_ != 0).
  bool try_push(std::function<void()> job) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (stopped_) return false;
      if (max_pending_ != 0 && jobs_.size() >= max_pending_) return false;
      jobs_.push_back(std::move(job));
    }
    cv_.notify_one();
    return true;
  }

  // Returns nullopt when queue is stopped and empty.
  std::optional<std::function<void()>> pop_wait() {
    std::unique_lock<std::mutex> lock(mu_);
    cv_.wait(lock, [&] { return stopped_ || !jobs_.empty(); });
    if (jobs_.empty()) {
      return std::nullopt;
    }
    auto job = std::move(jobs_.front());
    jobs_.pop_front();
    return job;
  }

  bool try_pop(std::function<void()>& out) {
    std::lock_guard<std::mutex> lock(mu_);
    if (jobs_.empty()) {
      return false;
    }
    out = std::move(jobs_.front());
    jobs_.pop_front();
    return true;
  }

  void shutdown() {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (stopped_) return;
      stopped_ = true;
    }
    cv_.notify_all();
  }

  [[nodiscard]] std::size_t size() const {
    std::lock_guard<std::mutex> lock(mu_);
    return jobs_.size();
  }

  void set_max_pending(std::size_t max_pending) {
    std::lock_guard<std::mutex> lock(mu_);
    max_pending_ = max_pending;
  }

private:
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> jobs_;
  bool stopped_ = false;
  std::size_t max_pending_ = 0; // 0 = unlimited
};

// Tracks completion of a group of submitted jobs (simple phase barrier primitive).
class JobGroup : public std::enable_shared_from_this<JobGroup> {
public:
  explicit JobGroup(std::size_t count = 0) : pending_(count) {}

  void add(std::size_t n = 1) {
    pending_.fetch_add(n, std::memory_order_relaxed);
  }

  void done() {
    if (pending_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      std::lock_guard<std::mutex> lock(mu_);
      cv_.notify_all();
    }
  }

  void wait() {
    std::unique_lock<std::mutex> lock(mu_);
    cv_.wait(lock, [&] { return pending_.load(std::memory_order_acquire) == 0; });
  }

  [[nodiscard]] bool complete() const {
    return pending_.load(std::memory_order_acquire) == 0;
  }

private:
  std::atomic<std::size_t> pending_{0};
  std::mutex mu_;
  std::condition_variable cv_;
};

// Fixed-size worker pool executing jobs from a shared queue.
class WorkerPool {
public:
  explicit WorkerPool(std::size_t worker_count, std::size_t max_pending = 0) : queue_(max_pending) {
    if (worker_count == 0) worker_count = 1;
    workers_.reserve(worker_count);
    for (std::size_t i = 0; i < worker_count; ++i) {
      workers_.emplace_back([this] { worker_loop(); });
    }
  }

  ~WorkerPool() { stop(); }

  WorkerPool(const WorkerPool&) = delete;
  WorkerPool& operator=(const WorkerPool&) = delete;

  template <class F>
  auto submit(F&& fn) -> std::future<std::invoke_result_t<F>> {
    using R = std::invoke_result_t<F>;
    auto task = std::make_shared<std::packaged_task<R()>>(std::forward<F>(fn));
    std::future<R> fut = task->get_future();
    queue_.push([task]() { (*task)(); });
    return fut;
  }

  template <class F>
  auto try_submit(F&& fn) -> std::optional<std::future<std::invoke_result_t<F>>> {
    using R = std::invoke_result_t<F>;
    auto task = std::make_shared<std::packaged_task<R()>>(std::forward<F>(fn));
    std::future<R> fut = task->get_future();
    if (!queue_.try_push([task]() { (*task)(); })) return std::nullopt;
    return fut;
  }

  template <class F>
  auto submit_tracked(const std::shared_ptr<JobGroup>& group, F&& fn)
      -> std::future<std::invoke_result_t<F>> {
    group->add(1);
    using R = std::invoke_result_t<F>;
    auto task = std::make_shared<std::packaged_task<R()>>(std::forward<F>(fn));
    std::future<R> fut = task->get_future();
    queue_.push([task, group]() {
      struct Guard {
        std::shared_ptr<JobGroup> g;
        ~Guard() { if (g) g->done(); }
      } guard{group};
      (*task)();
    });
    return fut;
  }

  void stop() {
    queue_.shutdown();
    for (auto& t : workers_) {
      if (t.joinable()) t.join();
    }
    workers_.clear();
  }

  JobQueue& queue() { return queue_; }
  [[nodiscard]] const JobQueue& queue() const { return queue_; }
  [[nodiscard]] std::size_t worker_count() const { return workers_.size(); }

private:
  void worker_loop() {
    while (auto job = queue_.pop_wait()) {
      (*job)();
    }
  }

  JobQueue queue_;
  std::vector<std::thread> workers_;
};

} // namespace facile::core
