#include "facile/world/light.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace facile::world::light;
using Pos3 = std::tuple<std::int32_t, std::int32_t, std::int32_t>;

static LightTables make_tables() {
  auto cell = [](std::uint8_t dampening, std::uint8_t emission, std::array<std::uint16_t, 6> faces) -> Cell {
    bool shaped = false;
    for (auto f : faces) if (f != kEmptyFace) shaped = true;
    return Cell{dampening, emission, shaped, faces};
  };
  return LightTables::from_parts(
      {
          cell(0, 0, {kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace}), // AIR
          cell(15, 0, {kFullFace, kFullFace, kFullFace, kFullFace, kFullFace, kFullFace}),      // STONE
          cell(0, 14, {kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace}), // TORCH
          cell(0, 0, {kFullFace, kEmptyFace, 2, 2, 2, 2}),                                       // SLAB
      },
      {false, true, false, true, true, true, false, true, false}, 3);
}

static constexpr std::uint32_t AIR = 0;
static constexpr std::uint32_t STONE = 1;
static constexpr std::uint32_t TORCH = 2;
static constexpr std::uint32_t SLAB = 3;

static ChunkMapWorld make_world(std::function<void(Chunk&)> edit) {
  ChunkMapWorld w;
  for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 1; ++x) {
    auto c = std::make_shared<Chunk>(x, z, ColumnLayout::vanilla());
    for (std::int32_t y = c->layout.min_y; y < 0; ++y) for (int i = 0; i < 256; ++i) c->set(i & 15, y, i >> 4, STONE);
    if (x == 0 && z == 0) edit(*c);
    w.chunks[{x, z}] = c;
  }
  auto tables = make_tables();
  std::vector<std::pair<std::int32_t, std::int32_t>> keys;
  for (auto& kv : w.chunks) keys.push_back(kv.first);
  for (auto [x, z] : keys) {
    std::array<std::array<const Chunk*, 3>, 3> region{};
    for (int dz = 0; dz < 3; ++dz) for (int dx = 0; dx < 3; ++dx) {
      auto it = w.chunks.find({x + dx - 1, z + dz - 1});
      region[dz][dx] = it == w.chunks.end() ? nullptr : it->second.get();
    }
    auto lit = light_chunk(region, tables, true);
    auto& c = *w.chunks.find(std::pair<std::int32_t, std::int32_t>{x, z})->second;
    apply_lighting(c, std::move(lit));
    c.lit = true;
  }
  return w;
}

static std::uint8_t sky_at(ChunkMapWorld& w, std::int32_t x, std::int32_t y, std::int32_t z) {
  auto it = w.chunks.find(std::pair<std::int32_t, std::int32_t>{x >> 4, z >> 4});
  return static_cast<std::uint8_t>(it->second->light_at(x & 15, y, z & 15) >> 4);
}
static std::uint8_t block_at(ChunkMapWorld& w, std::int32_t x, std::int32_t y, std::int32_t z) {
  auto it = w.chunks.find(std::pair<std::int32_t, std::int32_t>{x >> 4, z >> 4});
  return static_cast<std::uint8_t>(it->second->light_at(x & 15, y, z & 15) & 0xFu);
}

static int test_light_changes_dirty() {
  auto dirty = [](const std::vector<std::array<int,3>>& cells) {
    std::array<std::uint8_t, 4096> a{}; auto b = a;
    for (auto c : cells) b[(static_cast<std::size_t>(c[1]) << 8) | (static_cast<std::size_t>(c[2]) << 4) | static_cast<std::size_t>(c[0])] = 1;
    LightChanges changes;
    changes.keyed(kMinY, static_cast<std::int32_t>(kSections));
    changes.add(Pos3{0, 5, 0}, LightChanges::classes_differing(a, b));
    std::vector<Pos3> out;
    changes.dirty_sections([&](Pos3 p){ out.push_back(p); });
    std::sort(out.begin(), out.end());
    return out;
  };
  assert(dirty({}).empty());
  {
    auto d = dirty({{5,5,5},{9,1,14}});
    std::vector<Pos3> expect{Pos3{0,5,0}};
    assert(d == expect);
  }
  {
    auto d = dirty({{0,5,5}});
    std::vector<Pos3> expect{Pos3{-1,5,0}, Pos3{0,5,0}};
    assert(d == expect);
  }
  {
    auto d = dirty({{15,15,5}});
    std::vector<Pos3> expect{Pos3{0,5,0}, Pos3{0,6,0}, Pos3{1,5,0}, Pos3{1,6,0}};
    assert(d == expect);
  }
  assert(dirty({{0,0,0}}).size() == 8);
  return 0;
}

static int test_torch_falloff() {
  auto w = make_world([](Chunk& c){ c.set(8,0,8,TORCH); });
  assert(block_at(w,8,0,8) == 14);
  assert(block_at(w,9,0,8) == 13);
  assert(block_at(w,8,3,8) == 11);
  assert(block_at(w,8,-1,8) == 0);
  return 0;
}

static int test_bottom_slab_sky() {
  auto w = make_world([](Chunk& c){
    for (int x=4;x<13;++x) for (int z=4;z<13;++z) {
      c.set(x,3,z,SLAB);
      for (int y=0;y<3;++y) { bool wall = x==4||x==12||z==4||z==12; c.set(x,y,z, wall?STONE:AIR); }
    }
  });
  assert(sky_at(w,8,3,8) == 15);
  assert(sky_at(w,8,2,8) == 0);
  return 0;
}

static int test_empty_missing_neighbours_and_no_sky() {
  for (bool sky : {false, true}) {
    auto c = std::make_shared<Chunk>(0,0,ColumnLayout::vanilla());
    std::array<std::array<const Chunk*,3>,3> region{};
    region[1][1] = c.get();
    auto lights = light_chunk(region, make_tables(), sky);
    assert(lights.size() == kSections);
    const std::uint8_t expect = sky ? 0xF0u : 0x00u;
    for (const auto& l : lights) { assert(l.kind == Light::Kind::Uniform); assert(l.uniform == expect); }
  }
  return 0;
}

static int test_incremental_relight_matches_full_relight() {
  auto w = make_world([](Chunk& c){ c.set(8,0,8,TORCH); });
  auto tables = make_tables();
  std::vector<std::pair<Pos3, std::uint32_t>> edits = {
    {{8,0,8}, AIR}, {{9,1,8}, STONE}, {{3,2,3}, TORCH}, {{8,5,8}, SLAB}, {{8,-1,8}, AIR},
  };
  LightChanges changed;
  for (auto& [pos, state] : edits) {
    auto [x,y,z] = pos;
    w.chunks.find(std::pair<std::int32_t,std::int32_t>{x>>4, z>>4})->second->set(x&15, y, z&15, state);
    relight(w, tables, true, {pos}, false, changed);
  }
  std::array<std::array<const Chunk*,3>,3> region{};
  for (int dz=0; dz<3; ++dz) for (int dx=0; dx<3; ++dx) region[dz][dx] = w.chunks.find(std::pair<std::int32_t,std::int32_t>{dx-1,dz-1})->second.get();
  auto full = light_chunk(region, tables, true);
  auto& center = *w.chunks.find(std::pair<std::int32_t,std::int32_t>{0,0})->second;
  for (std::size_t si=0; si<full.size(); ++si) for (std::size_t i=0; i<4096; ++i) {
    if (full[si].get(i) != center.sections[si]->light_at(i)) { std::cerr << "mismatch si="<<si<<" i="<<i<<"\n"; return 1; }
  }
  return 0;
}

static int test_light_from_layers() {
  auto tables = make_tables();
  (void)tables;
  std::vector<std::pair<const std::uint8_t*, const std::uint8_t*>> layers(kSections, {nullptr,nullptr});
  std::array<std::uint8_t,2048> sky{}; sky.fill(0x33); for (int i=0;i<128;++i) sky[i]=0x77;
  std::array<std::uint8_t,2048> block{}; block.fill(0x55);
  layers[10].first = sky.data();
  layers[2].second = block.data();
  Chunk chunk(0,0,ColumnLayout::vanilla());
  std::array<std::uint8_t,256> above; above.fill(15);
  light_from_layers(chunk, layers, above, true);
  assert(chunk.lit && chunk.light_loaded);
  assert(chunk.sections[11]->light.kind == Light::Kind::Uniform && chunk.sections[11]->light.uniform == 0xF0);
  assert(chunk.sections[10]->light_at(0) == 0x70);
  assert(chunk.sections[10]->light_at(4095) == 0x30);
  assert(chunk.sections[9]->light.kind == Light::Kind::Uniform && chunk.sections[9]->light.uniform == 0x70);
  assert(chunk.sections[2]->light_at(100) == 0x75);
  assert(chunk.sections[0]->light.kind == Light::Kind::Uniform && chunk.sections[0]->light.uniform == 0x70);

  std::vector<std::pair<const std::uint8_t*, const std::uint8_t*>> upd(kSections, {nullptr,nullptr});
  std::array<std::uint8_t,2048> zeros{}; zeros.fill(0);
  std::array<std::uint8_t,2048> sevens{}; sevens.fill(0x77);
  upd[2].second = zeros.data();
  upd[3].first = sevens.data();
  auto changed = update_light_layers(chunk, upd, true);
  assert(changed.size() == 1 && changed[0] == 2);
  assert(chunk.sections[2]->light.kind == Light::Kind::Uniform && chunk.sections[2]->light.uniform == 0x70);
  std::array<std::uint8_t,2048> ff{}; ff.fill(0xFF);
  upd[3].first = ff.data();
  auto changed2 = update_light_layers(chunk, upd, false);
  assert(changed2.empty());
  return 0;
}

static int test_changes_dirty_sections_within_a_block_of_each_cell() {
  std::vector<Pos3> cells;
  for (int x : {-17,-16,-1,0,7,15,16,31})
    for (int y : {kMinY, kMinY+15, kMinY+16, 70, 79, 80, kMinY+kHeight-1})
      for (int z : {-33,-32,5,15}) cells.push_back({x,y,z});
  for (int n : {1,2,(int)cells.size()}) {
    for (int start = 0; start < std::min<int>((int)cells.size(), 8); ++start) {
      std::vector<Pos3> some;
      for (int k=0;k<n;++k) some.push_back(cells[(start+k)%cells.size()]);
      LightChanges changes;
      changes.keyed(kMinY, static_cast<std::int32_t>(kSections));
      for (auto c : some) changes.push(c);
      std::vector<Pos3> dirty; changes.dirty_sections([&](Pos3 p){ dirty.push_back(p); });
      std::sort(dirty.begin(), dirty.end()); dirty.erase(std::unique(dirty.begin(), dirty.end()), dirty.end());
      std::vector<Pos3> expected;
      for (auto [x,y,z] : some) {
        for (int dx=-1;dx<=1;++dx) for (int dy=-1;dy<=1;++dy) for (int dz=-1;dz<=1;++dz) {
          int s = (y + dy - kMinY) >> 4;
          if (s >= 0 && s < (int)kSections) expected.push_back({(x+dx)>>4, s, (z+dz)>>4});
        }
      }
      std::sort(expected.begin(), expected.end()); expected.erase(std::unique(expected.begin(), expected.end()), expected.end());
      if (dirty != expected) { std::cerr << "dirty mismatch n="<<n<<" start="<<start<<"\n"; return 1; }
    }
  }
  return 0;
}

int main() {
  int fails = 0;
  struct Case { const char* name; int (*fn)(); } cases[] = {
    {"light_changes_dirty", test_light_changes_dirty},
    {"torch_falloff", test_torch_falloff},
    {"bottom_slab_sky", test_bottom_slab_sky},
    {"empty_missing_neighbours_and_no_sky", test_empty_missing_neighbours_and_no_sky},
    {"incremental_relight_matches_full_relight", test_incremental_relight_matches_full_relight},
    {"light_from_layers", test_light_from_layers},
    {"changes_dirty_sections_within_a_block_of_each_cell", test_changes_dirty_sections_within_a_block_of_each_cell},
  };
  for (auto& c : cases) {
    try {
      int r = c.fn();
      if (r != 0) { std::cerr << "FAIL: " << c.name << "\n"; ++fails; }
      else { std::cout << "ok: " << c.name << "\n"; }
    } catch (const std::exception& e) {
      std::cerr << "FAIL: " << c.name << ": " << e.what() << "\n"; ++fails;
    }
  }
  if (fails) { std::cerr << fails << " failures\n"; return 1; }
  std::cout << "all ok\n";
  return 0;
}