#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace facile::core {

// Immutable, generation-indexed handoff from the simulation thread to readers.
//
// Readers take a shared_ptr copy under a short lock, so a published value stays
// alive even after newer snapshots replace its slot. The payload itself is
// const: workers and presentation never mutate a published snapshot.
template <class T>
class SnapshotBuffer {
public:
  using Ptr = std::shared_ptr<const T>;

  SnapshotBuffer() = default;
  SnapshotBuffer(const SnapshotBuffer&) = delete;
  SnapshotBuffer& operator=(const SnapshotBuffer&) = delete;

  void publish(T value) { publish(std::make_shared<const T>(std::move(value))); }

  void publish(Ptr value) {
    if (!value) return;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ++generation_;
      slots_[generation_ % slots_.size()] = std::move(value);
    }
  }

  [[nodiscard]] Ptr latest() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (generation_ == 0) return {};
    return slots_[generation_ % slots_.size()];
  }

  [[nodiscard]] std::uint64_t generation() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return generation_;
  }

  void clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    generation_ = 0;
    slots_.fill({});
  }

private:
  static constexpr std::size_t kSlotCount = 3;
  mutable std::mutex mutex_;
  std::array<Ptr, kSlotCount> slots_{};
  std::uint64_t generation_ = 0;
};

} // namespace facile::core
