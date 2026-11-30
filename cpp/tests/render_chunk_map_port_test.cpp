#include "facile/world/render_chunk_map.hpp"

#include <iostream>
#include <vector>

using namespace facile::world::render;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL " << __LINE__ << ": " #cond "\n"; ++failures; } } while(0)
#define CHECK_EQ(a,b) do { auto va=(a); auto vb=(b); if (!(va==vb)) { std::cerr << "FAIL " << __LINE__ << ": " << va << " != " << vb << "\n"; ++failures; } } while(0)

static std::vector<ChunkMembershipDelta> kinds(const std::optional<std::vector<std::pair<std::uint64_t, ChunkMembershipDelta>>>& deltas) {
  std::vector<ChunkMembershipDelta> out;
  if (!deltas) return out;
  std::uint64_t last = 0;
  for (auto& [rev, d] : *deltas) { CHECK(rev > last); last = rev; out.push_back(d); }
  return out;
}

static void test_membership_tokens_track_keys_and_map_replacement_only() {
  RenderChunkMap map;
  const auto empty_rev = map.membership_revision();
  map.clear();
  map.remove({0,0});
  CHECK_EQ(empty_rev, map.membership_revision());
  auto chunk = std::make_shared<Chunk>(Chunk::empty(0,0));
  map.insert({0,0}, chunk);
  const auto inserted = map.membership_revision();
  CHECK(inserted != empty_rev);
  map.insert({0,0}, chunk); // same key, payload replace
  auto* p = map.get_mut({0,0});
  CHECK(p != nullptr);
  (*p)->lit = true;
  for (auto& kv : map.columns_mut()) kv.second->light_loaded = true;
  CHECK_EQ(inserted, map.membership_revision());
  map.remove({0,0});
  map.insert({1,0}, std::make_shared<Chunk>(Chunk::empty(1,0)));
  CHECK_EQ(map.size(), (std::size_t)1);
  CHECK(inserted != map.membership_revision());
  const auto replaced = map.membership_revision();
  map.clear();
  CHECK(replaced != map.membership_revision());
}

static void test_deltas_since_ignores_revisions_other_maps_take() {
  RenderChunkMap map;
  RenderChunkMap other;
  auto chunk = std::make_shared<Chunk>(Chunk::empty(0,0));
  map.insert({0,0}, chunk);
  const auto seen = map.membership_revision();
  for (ChunkKey key : {ChunkKey{1,0}, ChunkKey{2,0}, ChunkKey{3,0}}) other.insert(key, std::make_shared<Chunk>(Chunk::empty(key.first,key.second)));
  map.insert({0,0}, std::make_shared<Chunk>(Chunk::empty(0,0))); // payload only
  map.insert({4,0}, std::make_shared<Chunk>(Chunk::empty(4,0)));
  map.remove({0,0});
  auto ds = map.deltas_since(seen);
  CHECK(ds.has_value());
  auto k = kinds(ds);
  CHECK_EQ(k.size(), (std::size_t)2);
  CHECK(k[0] == ChunkMembershipDelta::added({4,0}));
  CHECK(k[1] == ChunkMembershipDelta::removed({0,0}));
  auto cur = map.deltas_since(map.membership_revision());
  CHECK(cur.has_value());
  CHECK(cur->empty());
  CHECK(!map.deltas_since(other.membership_revision()).has_value());
}

static void test_deltas_since_none_for_interleaved_revision_from_another_map() {
  RenderChunkMap map;
  RenderChunkMap other;
  auto chunk = std::make_shared<Chunk>(Chunk::empty(0,0));
  map.insert({0,0}, chunk);
  const auto seen = map.membership_revision();
  other.insert({1,0}, std::make_shared<Chunk>(Chunk::empty(1,0)));
  const auto foreign = other.membership_revision();
  map.insert({2,0}, std::make_shared<Chunk>(Chunk::empty(2,0)));
  CHECK(!map.deltas_since(foreign).has_value());
  auto ds = map.deltas_since(seen);
  CHECK(ds.has_value());
  auto k = kinds(ds);
  CHECK_EQ(k.size(), (std::size_t)1);
  CHECK(k[0] == ChunkMembershipDelta::added({2,0}));
}

static void test_deltas_since_none_for_a_revision_the_ring_dropped() {
  RenderChunkMap map;
  auto chunk = std::make_shared<Chunk>(Chunk::empty(0,0));
  const auto created = map.membership_revision();
  std::vector<std::uint64_t> revisions;
  const int changes = 256 + 1; // MAX_RECENT_DELTAS + 1
  for (int i = 0; i < changes; ++i) {
    map.insert({i, 0}, std::make_shared<Chunk>(Chunk::empty(i,0)));
    revisions.push_back(map.membership_revision());
  }
  const auto first = revisions.front();
  std::vector<std::uint64_t> kept(revisions.begin() + 1, revisions.end());
  CHECK(!map.deltas_since(created).has_value());
  auto ds = map.deltas_since(first);
  CHECK(ds.has_value());
  CHECK_EQ(ds->size(), kept.size());
}

static void test_deltas_since_none_across_a_clear() {
  RenderChunkMap map;
  auto chunk = std::make_shared<Chunk>(Chunk::empty(0,0));
  map.insert({0,0}, chunk);
  const auto before = map.membership_revision();
  map.clear();
  CHECK(!map.deltas_since(before).has_value());
  const auto cleared = map.membership_revision();
  map.insert({1,0}, std::make_shared<Chunk>(Chunk::empty(1,0)));
  auto ds = map.deltas_since(cleared);
  CHECK(ds.has_value());
  auto k = kinds(ds);
  CHECK_EQ(k.size(), (std::size_t)1);
  CHECK(k[0] == ChunkMembershipDelta::added({1,0}));
}

static void test_fresh_chunks_tracking() {
  RenderChunkMap map;
  CHECK(!map.has_fresh());
  auto chunk = std::make_shared<Chunk>(Chunk::empty(1,2));
  chunk->fresh = true;
  map.insert({1,2}, chunk);
  CHECK(map.has_fresh());
  auto fk = map.fresh_keys_ordered();
  CHECK_EQ(fk.size(), (std::size_t)1);
  CHECK(fk[0] == ChunkKey(1,2));
  map.remove_fresh({1,2});
  CHECK(!map.has_fresh());
  auto chunk2 = std::make_shared<Chunk>(Chunk::empty(3,4));
  chunk2->fresh = true;
  map.insert({3,4}, chunk2);
  CHECK(map.has_fresh());
  map.remove({3,4});
  CHECK(!map.has_fresh());
}

static void test_fresh_keys_ordered_matches_chunk_map_iteration_order() {
  RenderChunkMap map;
  std::vector<ChunkKey> keys = {{-5,10},{12,-3},{0,0},{7,8},{-1,-1},{4,4}};
  for (std::size_t i = 0; i < keys.size(); ++i) {
    auto chunk = std::make_shared<Chunk>(Chunk::empty(keys[i].first, keys[i].second));
    chunk->fresh = (i % 2 == 0);
    map.insert(keys[i], chunk);
  }
  auto ordered = map.fresh_keys_ordered();
  std::vector<ChunkKey> expected;
  for (const auto& kv : map.columns()) if (map.has_fresh()) {
    // replicate: filter by fresh set membership in column iteration order
  }
  expected.clear();
  // build expected same way as implementation: iterate columns, filter by fresh.
  for (const auto& kv : map.columns()) {
    // we don't have direct fresh.contains - but we can check by rebuilding from known keys
    bool is_fresh = false;
    for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == kv.first && (i % 2 == 0)) is_fresh = true;
    if (is_fresh) expected.push_back(kv.first);
  }
  CHECK(ordered == expected);
  CHECK_EQ(ordered.size(), (std::size_t)3);
}

static void test_surrounded_follows_loads_unloads_and_clears() {
  auto expected = [](const RenderChunkMap& map, ChunkKey key) {
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx)
        if (!map.contains_key({key.first + dx, key.second + dz})) return false;
    return true;
  };
  RenderChunkMap map;
  std::uint32_t seed = 0x2545f491u;
  auto next = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
  for (int step = 0; step < 4000; ++step) {
    ChunkKey key{static_cast<std::int32_t>(next() % 9) - 4, static_cast<std::int32_t>(next() % 9) - 4};
    if (next() % 3 == 0) map.remove(key);
    else map.insert(key, std::make_shared<Chunk>(Chunk::empty(key.first, key.second)));
    if (step == 2500) map.clear();
    for (int x = -6; x <= 6; ++x)
      for (int z = -6; z <= 6; ++z)
        CHECK(map.surrounded({x,z}) == expected(map, {x,z}));
  }
}

int main() {
  test_membership_tokens_track_keys_and_map_replacement_only();
  test_deltas_since_ignores_revisions_other_maps_take();
  test_deltas_since_none_for_interleaved_revision_from_another_map();
  test_deltas_since_none_for_a_revision_the_ring_dropped();
  test_deltas_since_none_across_a_clear();
  test_fresh_chunks_tracking();
  test_fresh_keys_ordered_matches_chunk_map_iteration_order();
  test_surrounded_follows_loads_unloads_and_clears();
  if (failures) { std::cerr << failures << " failures\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
