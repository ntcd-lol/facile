#pragma once

#include "facile/world/chunk_map.hpp"

#include <atomic>
#include <cstdint>
#include <string>

namespace facile::world {

// Bootstrap level scaffold: one dimension/world partition owned by integrated server.
// Future: entities, block ticks, lighting queues, region I/O, per-level scheduler integration.
class Level {
public:
  explicit Level(std::string name = "overworld") : name_(std::move(name)) {}

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] ChunkMap& chunks() { return chunks_; }
  [[nodiscard]] const ChunkMap& chunks() const { return chunks_; }

  // Bootstrap tick: increments counter; future work will run block/entity systems via controller jobs.
  void tick() { tick_count_.fetch_add(1, std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t tick_count() const { return tick_count_.load(std::memory_order_relaxed); }

private:
  std::string name_;
  ChunkMap chunks_;
  std::atomic<std::uint64_t> tick_count_{0};
};

} // namespace facile::world
