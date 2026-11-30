#pragma once

#include "facile/world/chunk.hpp"

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::world {

// Thread-safe chunk container for controller-driven parallel workloads.
// Reads take shared lock; mutations take unique lock.
class ChunkMap {
public:
  using ChunkPtr = std::shared_ptr<Chunk>;

  ChunkPtr get_or_create(const facile::core::ChunkPos& pos) {
    {
      std::shared_lock lock(mu_);
      auto it = chunks_.find(key(pos));
      if (it != chunks_.end()) return it->second;
    }
    std::unique_lock lock(mu_);
    auto k = key(pos);
    auto it = chunks_.find(k);
    if (it != chunks_.end()) return it->second;
    auto chunk = std::make_shared<Chunk>(pos);
    chunks_.emplace(k, chunk);
    return chunk;
  }

  void put(const facile::core::ChunkPos& pos, ChunkPtr chunk) {
    std::unique_lock lock(mu_);
    chunks_[key(pos)] = std::move(chunk);
  }

  ChunkPtr get(const facile::core::ChunkPos& pos) const {
    std::shared_lock lock(mu_);
    auto it = chunks_.find(key(pos));
    return it == chunks_.end() ? nullptr : it->second;
  }

  bool erase(const facile::core::ChunkPos& pos) {
    std::unique_lock lock(mu_);
    return chunks_.erase(key(pos)) > 0;
  }

  [[nodiscard]] std::size_t size() const {
    std::shared_lock lock(mu_);
    return chunks_.size();
  }

  template <class Fn>
  void for_each(Fn&& fn) const {
    std::vector<ChunkPtr> snapshot;
    {
      std::shared_lock lock(mu_);
      snapshot.reserve(chunks_.size());
      for (const auto& [_, c] : chunks_) snapshot.push_back(c);
    }
    for (const auto& c : snapshot) fn(c);
  }

private:
  [[nodiscard]] static std::uint64_t key(const facile::core::ChunkPos& pos) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(pos.x)) |
           (static_cast<std::uint64_t>(static_cast<std::uint32_t>(pos.z)) << 32);
  }

  mutable std::shared_mutex mu_;
  std::unordered_map<std::uint64_t, ChunkPtr> chunks_;
};

} // namespace facile::world
