#pragma once

// Parity port of horizon-client-render chunk_map.rs membership/delta structures.
// Kept separate from facile::world::ChunkMap to avoid conflicting with the app draw path.

#include "facile/world/render_chunk.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace facile::world::render {

struct ChunkKeyHash {
  std::size_t operator()(const std::pair<std::int32_t, std::int32_t>& k) const noexcept {
    const std::uint64_t x = static_cast<std::uint32_t>(k.first);
    const std::uint64_t z = static_cast<std::uint32_t>(k.second);
    return std::hash<std::uint64_t>{}((x << 32) ^ z);
  }
};

using ChunkKey = std::pair<std::int32_t, std::int32_t>;

enum class ChunkMembershipDeltaKind : std::uint8_t { Added, Removed, Reset };

struct ChunkMembershipDelta {
  ChunkMembershipDeltaKind kind = ChunkMembershipDeltaKind::Reset;
  ChunkKey key{0, 0};
  static ChunkMembershipDelta added(ChunkKey k) { return {ChunkMembershipDeltaKind::Added, k}; }
  static ChunkMembershipDelta removed(ChunkKey k) { return {ChunkMembershipDeltaKind::Removed, k}; }
  static ChunkMembershipDelta reset() { return {ChunkMembershipDeltaKind::Reset, {0, 0}}; }
  friend bool operator==(const ChunkMembershipDelta& a, const ChunkMembershipDelta& b) {
    return a.kind == b.kind && (a.kind == ChunkMembershipDeltaKind::Reset || a.key == b.key);
  }
};

class RenderChunkMap {
public:
  using Columns = std::unordered_map<ChunkKey, std::shared_ptr<Chunk>, ChunkKeyHash>;

  RenderChunkMap() : revision_(next_revision()), min_valid_revision_(revision_) {}

  [[nodiscard]] std::uint64_t membership_revision() const { return revision_; }
  [[nodiscard]] std::size_t size() const { return columns_.size(); }
  [[nodiscard]] bool empty() const { return columns_.empty(); }
  [[nodiscard]] bool contains_key(const ChunkKey& k) const { return columns_.find(k) != columns_.end(); }

  const Columns& columns() const { return columns_; }
  Columns& columns_mut() { return columns_; }

  std::shared_ptr<Chunk> get(const ChunkKey& k) const {
    auto it = columns_.find(k);
    return it == columns_.end() ? nullptr : it->second;
  }
  std::shared_ptr<Chunk>* get_mut(const ChunkKey& k) {
    auto it = columns_.find(k);
    return it == columns_.end() ? nullptr : &it->second;
  }

  std::shared_ptr<Chunk> insert(ChunkKey key, std::shared_ptr<Chunk> chunk) {
    if (chunk->fresh) fresh_.insert(key);
    else fresh_.erase(key);
    auto it = columns_.find(key);
    std::shared_ptr<Chunk> previous;
    if (it != columns_.end()) {
      previous = std::move(it->second);
      it->second = std::move(chunk);
    } else {
      columns_.emplace(key, std::move(chunk));
      for (std::int32_t dz = -1; dz <= 1; ++dz)
        for (std::int32_t dx = -1; dx <= 1; ++dx)
          near_[{key.first + dx, key.second + dz}] += 1;
      revision_ = next_revision();
      record_delta(ChunkMembershipDelta::added(key));
    }
    return previous;
  }

  std::shared_ptr<Chunk> remove(const ChunkKey& key) {
    fresh_.erase(key);
    auto it = columns_.find(key);
    if (it == columns_.end()) return nullptr;
    auto previous = std::move(it->second);
    columns_.erase(it);
    for (std::int32_t dz = -1; dz <= 1; ++dz)
      for (std::int32_t dx = -1; dx <= 1; ++dx) {
        ChunkKey nk{key.first + dx, key.second + dz};
        auto nit = near_.find(nk);
        if (nit != near_.end()) {
          nit->second -= 1;
          if (nit->second == 0) near_.erase(nit);
        }
      }
    revision_ = next_revision();
    record_delta(ChunkMembershipDelta::removed(key));
    return previous;
  }

  void clear() {
    if (columns_.empty()) return;
    columns_.clear();
    fresh_.clear();
    near_.clear();
    revision_ = next_revision();
    recent_deltas_.clear();
    recent_deltas_.push_back({revision_, ChunkMembershipDelta::reset()});
    min_valid_revision_ = revision_;
  }

  [[nodiscard]] std::optional<std::vector<std::pair<std::uint64_t, ChunkMembershipDelta>>> deltas_since(
      std::uint64_t last_revision) const {
    if (last_revision == 0 || last_revision < min_valid_revision_ || last_revision > revision_ || recent_deltas_.empty())
      return std::nullopt;
    std::size_t pos = 0;
    while (pos < recent_deltas_.size() && recent_deltas_[pos].first <= last_revision) ++pos;
    bool is_own = last_revision == min_valid_revision_ || (pos > 0 && recent_deltas_[pos - 1].first == last_revision);
    if (!is_own) return std::nullopt;
    std::vector<std::pair<std::uint64_t, ChunkMembershipDelta>> out;
    for (std::size_t i = pos; i < recent_deltas_.size(); ++i) {
      if (recent_deltas_[i].second.kind == ChunkMembershipDeltaKind::Reset) return std::nullopt;
      out.push_back(recent_deltas_[i]);
    }
    return out;
  }

  [[nodiscard]] bool surrounded(ChunkKey key) const {
    auto it = near_.find(key);
    return it != near_.end() && it->second == 9;
  }

  [[nodiscard]] bool has_fresh() const { return !fresh_.empty(); }
  void remove_fresh(const ChunkKey& key) { fresh_.erase(key); }

  [[nodiscard]] std::vector<ChunkKey> fresh_keys_ordered() const {
    if (fresh_.empty()) return {};
    if (fresh_.size() == 1) return {*fresh_.begin()};
    std::vector<ChunkKey> out;
    out.reserve(fresh_.size());
    // Match iteration order of columns, filtered by fresh.
    for (const auto& kv : columns_) if (fresh_.count(kv.first)) out.push_back(kv.first);
    return out;
  }

  template <class Fn> void for_each(Fn&& fn) const { for (const auto& kv : columns_) fn(kv.first, kv.second); }

private:
  static constexpr std::size_t kMaxRecentDeltas = 256;
  static std::uint64_t next_revision() {
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
  }

  void record_delta(ChunkMembershipDelta delta) {
    if (recent_deltas_.size() >= kMaxRecentDeltas) {
      min_valid_revision_ = recent_deltas_.front().first;
      recent_deltas_.pop_front();
    }
    recent_deltas_.push_back({revision_, delta});
  }

  Columns columns_;
  std::uint64_t revision_ = 0;
  std::uint64_t min_valid_revision_ = 0;
  std::deque<std::pair<std::uint64_t, ChunkMembershipDelta>> recent_deltas_;
  std::unordered_set<ChunkKey, ChunkKeyHash> fresh_;
  std::unordered_map<ChunkKey, std::uint8_t, ChunkKeyHash> near_;
};

} // namespace facile::world::render
