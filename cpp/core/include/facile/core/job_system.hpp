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
  JobQueue() = default;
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

private:
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> jobs_;
  bool stopped_ = false;
};

// Fixed-size worker pool executing jobs from a shared queue.
class WorkerPool {
public:
  explicit WorkerPool(std::size_t worker_count) {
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

  void stop() {
    queue_.shutdown();
    for (auto& t : workers_) {
      if (t.joinable()) t.join();
    }
    workers_.clear();
  }

  JobQueue& queue() { return queue_; }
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
