#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace facile::core {

// Bounded MPSC-ish command channel. Producers serialize through a short mutex,
// the simulation thread drains messages in submission order once per tick.
template <class T>
class MessageQueue {
public:
  explicit MessageQueue(std::size_t capacity = 0) : capacity_(capacity) {}
  MessageQueue(const MessageQueue&) = delete;
  MessageQueue& operator=(const MessageQueue&) = delete;

  // Non-blocking form used by input producers that must never stall presentation.
  bool try_push(T value) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (closed_ || (capacity_ != 0 && messages_.size() >= capacity_)) return false;
      messages_.push_back(std::move(value));
    }
    cv_.notify_one();
    return true;
  }

  // Blocking form with capacity/backpressure and a close() escape hatch.
  bool push(T value) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [&] { return closed_ || capacity_ == 0 || messages_.size() < capacity_; });
      if (closed_) return false;
      messages_.push_back(std::move(value));
    }
    cv_.notify_one();
    return true;
  }

  [[nodiscard]] std::optional<T> try_pop() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (messages_.empty()) return std::nullopt;
    T value = std::move(messages_.front());
    messages_.pop_front();
    return value;
  }

  template <class Fn>
  std::size_t drain(Fn&& fn) {
    std::deque<T> batch;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      batch.swap(messages_);
    }
    const std::size_t count = batch.size();
    for (T& value : batch) fn(std::move(value));
    return count;
  }

  void close() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (closed_) return;
      closed_ = true;
    }
    cv_.notify_all();
  }

  [[nodiscard]] std::size_t size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return messages_.size();
  }

  [[nodiscard]] bool closed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return closed_;
  }

  void set_capacity(std::size_t capacity) {
    std::lock_guard<std::mutex> lock(mutex_);
    capacity_ = capacity;
  }

private:
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<T> messages_;
  std::size_t capacity_ = 0;
  bool closed_ = false;
};

} // namespace facile::core
