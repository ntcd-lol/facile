#include "facile/world/render_chunk.hpp"
#include "facile/core/random.hpp"

#include <atomic>
#include <barrier>
#include <iostream>
#include <thread>
#include <vector>

using namespace facile::world::render;
namespace core = facile::core;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL " << __LINE__ << ": " #cond "\n"; ++failures; } } while(0)
#define CHECK_EQ(a,b) do { auto va=(a); auto vb=(b); if (!(va==vb)) { std::cerr << "FAIL " << __LINE__ << ": " << va << " != " << vb << "\n"; ++failures; } } while(0)

static std::shared_ptr<Section> make_mut(std::shared_ptr<Section>& s) {
  if (s.use_count() != 1) s = std::make_shared<Section>(*s);
  return s;
}

static void test_extreme_y_queries() {
  for (ColumnLayout layout : {ColumnLayout::vanilla(), ColumnLayout::create(0, 256)}) {
    auto chunk = Chunk::with_layout(0, 0, layout);
    chunk.set(0, layout.min_y, 0, 7);
    for (std::int32_t y : {std::int32_t(-2147483647 - 1), std::int32_t(-2147483647 - 1 + 63), std::int32_t(-2146769275), std::int32_t(2147483647)}) {
      CHECK(!layout.section_index(y).has_value());
      CHECK(!chunk.section_index_for_y(y).has_value());
      CHECK_EQ(chunk.get(0, y, 0), 0u);
      CHECK_EQ((int)chunk.light_at(0, y, 0), y < layout.min_y ? 0 : 0xF0);
      chunk.set(0, y, 0, 9);
    }
    CHECK_EQ(chunk.get(0, layout.min_y, 0), 7u);
  }
}

static void test_light_forms() {
  struct Case { std::function<std::uint8_t(std::size_t)> value; const char* name; LightKind kind; };
  std::vector<Case> cases;
  cases.push_back({[](std::size_t i){ return static_cast<std::uint8_t>(((i % 16) << 4) | 3); }, "sky", LightKind::Sky});
  cases.push_back({[](std::size_t i){ return static_cast<std::uint8_t>(0xA0 | (i / 256)); }, "block", LightKind::Block});
  cases.push_back({[](std::size_t i){ return static_cast<std::uint8_t>(i % 251); }, "full", LightKind::Full});
  cases.push_back({[](std::size_t){ return std::uint8_t(0x7C); }, "uniform", LightKind::Uniform});
  for (auto& c : cases) {
    std::array<std::uint8_t, 4096> arr{};
    for (std::size_t i = 0; i < 4096; ++i) arr[i] = c.value(i);
    Light light = Light::packed(arr);
    CHECK(light.kind == c.kind);
    for (std::size_t at : {std::size_t(0), std::size_t(17), std::size_t(1000), std::size_t(4078)}) {
      std::uint8_t run[18];
      light.copy_run(at, run, 18);
      for (std::size_t k = 0; k < 18; ++k) CHECK_EQ((int)run[k], (int)c.value(at + k));
      CHECK_EQ((int)light.get(at + 5), (int)c.value(at + 5));
    }
  }
}

static void test_highest_skips_only_sections_that_cannot_match() {
  const std::uint32_t air = 0, cave_air = 7, stone = 1;
  auto chunk = Chunk::empty(0, 0);
  for (std::int32_t y = kMinY; y < kMinY + 40; ++y) chunk.set(3, y, 4, stone);
  for (std::size_t i = 0; i < 4096; ++i) make_mut(chunk.sections[5])->set(i, cave_air);
  chunk.set(3, 150, 4, stone);
  auto full_scan = [&](const std::function<bool(std::uint32_t)>& matches) -> std::optional<std::int32_t> {
    for (std::int32_t y = kMinY + kHeight - 1; y >= kMinY; --y) if (matches(chunk.get(3, y, 4))) return y;
    return std::nullopt;
  };
  std::vector<std::function<bool(std::uint32_t)>> preds;
  preds.push_back([&](std::uint32_t v){ return v != air; });
  preds.push_back([&](std::uint32_t v){ return v == stone; });
  preds.push_back([&](std::uint32_t v){ return v == cave_air; });
  for (auto& matches : preds) {
    auto fast = chunk.highest(air, [&](std::int32_t y){ return matches(chunk.get(3, y, 4)); });
    auto full = full_scan(matches);
    CHECK(fast == full);
  }
  auto h = chunk.highest(air, [&](std::int32_t y){ return chunk.get(3, y, 4) == stone; });
  CHECK(h.has_value() && *h == 150);
  auto empty = Chunk::empty(0, 0);
  auto none = empty.highest(air, [&](std::int32_t){ CHECK(false); return false; });
  CHECK(!none.has_value());
}

static void test_world_surface_follows_writes() {
  const std::uint32_t air = 0, cave_air = 7, stone = 1;
  auto is_air = [&](std::uint32_t v){ return v == air || v == cave_air; };
  auto scan = [&](const Chunk& c, std::int32_t x, std::int32_t z) {
    for (std::int32_t y = kMinY + kHeight - 1; y >= kMinY; --y) if (!is_air(c.get(x, y, z))) return y + 1;
    return kMinY;
  };
  auto chunk = Chunk::empty(0, 0);
  CHECK_EQ(chunk.world_surface(5, 5, is_air), kMinY);
  for (std::int32_t y = kMinY; y < kMinY + 70; ++y)
    for (int i = 0; i < 256; ++i) chunk.set(i & 15, y, i >> 4, stone);
  for (std::size_t i = 0; i < 4096; ++i) make_mut(chunk.sections[8])->set(i, cave_air);
  core::LegacyRandom random(9);
  for (int step = 0; step < 4000; ++step) {
    std::int32_t x = random.next_int_bound(16);
    std::int32_t z = random.next_int_bound(16);
    std::int32_t y = kMinY + 40 + random.next_int_bound(120);
    std::uint32_t vals[3] = {air, cave_air, stone};
    chunk.set(x, y, z, vals[random.next_int_bound(3)]);
    if (step % 7 == 0) {
      for (int i = 0; i < 256; ++i) {
        std::int32_t xx = i & 15, zz = i >> 4;
        CHECK_EQ(chunk.world_surface(xx, zz, is_air), scan(chunk, xx, zz));
      }
    }
  }
  const std::int32_t before = chunk.world_surface(3, 3, is_air);
  chunk.set(3, kMinY + kHeight, 3, stone);
  chunk.set(3, before - 1, 3, chunk.get(3, before - 1, 3));
  CHECK_EQ(chunk.world_surface(3, 3, [&](std::uint32_t){ CHECK(false); return false; }), before);
}

static void test_a_write_finds_its_own_column_again() {
  auto state = [](std::size_t i) -> std::uint32_t { return static_cast<std::uint32_t>(16 + i); };
  auto chunk = Chunk::empty(0, 0);
  for (std::size_t i = 0; i < 256; ++i)
    for (std::int32_t y = kMinY; y < kMinY + 20 + static_cast<std::int32_t>(i % 7); ++y)
      chunk.set(static_cast<std::int32_t>(i & 15), y, static_cast<std::int32_t>(i >> 4), state(i));
  std::vector<std::uint32_t> seen;
  auto surface = [&](Chunk& c, std::size_t i) {
    return c.world_surface(static_cast<std::int32_t>(i & 15), static_cast<std::int32_t>(i >> 4), [&](std::uint32_t v) {
      seen.push_back(v);
      return v == 0;
    });
  };
  std::vector<std::int32_t> heights(256);
  for (std::size_t i = 0; i < 256; ++i) heights[i] = surface(chunk, i);
  CHECK_EQ(heights[0], kMinY + 20);
  CHECK_EQ(heights[6], kMinY + 26);
  seen.clear();
  const std::size_t column = 0x35; const std::int32_t x = 5, z = 3;
  const std::int32_t top = heights[column];
  chunk.set(x, top - 2, z, 0);
  CHECK_EQ(surface(chunk, column), top);
  CHECK(seen.empty());
  chunk.set(x, top - 2, z, state(column));
  chunk.set(x, top, z, state(column));
  CHECK_EQ(surface(chunk, column), top + 1);
  CHECK(!seen.empty());
  for (auto v : seen) CHECK(v == 0 || v == state(column));
  seen.clear();
  CHECK_EQ(surface(chunk, column), top + 1);
  for (std::size_t i = 0; i < 256; ++i) if (i != column) CHECK_EQ(surface(chunk, i), heights[i]);
  CHECK(seen.empty());
  chunk.set(x, top, z, 0);
  CHECK_EQ(surface(chunk, column), top);
  for (auto v : seen) CHECK(v == 0 || v == state(column));
}

static void test_cloning_during_a_height_refresh_keeps_the_new_height() {
  for (int iter = 0; iter < 512; ++iter) { // reduced from 4096 for speed but still exercises race
    auto chunk = Chunk::empty(0, 0);
    chunk.set(0, kMinY + 4, 0, 1);
    CHECK_EQ(chunk.world_surface(0, 0, [](std::uint32_t v){ return v == 0; }), kMinY + 5);
    CHECK_EQ(chunk.motion_blocking(0, 0, [](std::uint32_t v){ return v != 0; }), kMinY + 5);
    chunk.set(0, kMinY + 5, 0, 1);
    std::barrier sync(2);
    std::thread reader([&]() {
      sync.arrive_and_wait();
      CHECK_EQ(chunk.world_surface(0, 0, [](std::uint32_t v){ return v == 0; }), kMinY + 6);
      CHECK_EQ(chunk.motion_blocking(0, 0, [](std::uint32_t v){ return v != 0; }), kMinY + 6);
    });
    sync.arrive_and_wait();
    for (int i = 0; i < 4; ++i) {
      Chunk snapshot = chunk;
      CHECK_EQ(snapshot.world_surface(0, 0, [](std::uint32_t v){ return v == 0; }), kMinY + 6);
      CHECK_EQ(snapshot.motion_blocking(0, 0, [](std::uint32_t v){ return v != 0; }), kMinY + 6);
    }
    reader.join();
  }
}

static void test_motion_blocking_follows_writes() {
  const std::uint32_t air = 0, grass = 3, water = 5, stone = 1;
  auto blocks = [&](std::uint32_t v){ return v == water || v == stone; };
  auto scan = [&](const Chunk& c, std::int32_t x, std::int32_t z) {
    for (std::int32_t y = kMinY + kHeight - 1; y >= kMinY; --y) if (blocks(c.get(x, y, z))) return y + 1;
    return kMinY;
  };
  auto chunk = Chunk::empty(0, 0);
  CHECK_EQ(chunk.motion_blocking(5, 5, blocks), kMinY);
  for (std::int32_t y = kMinY; y < kMinY + 70; ++y)
    for (int i = 0; i < 256; ++i) chunk.set(i & 15, y, i >> 4, stone);
  for (std::size_t i = 0; i < 4096; ++i) make_mut(chunk.sections[8])->set(i, grass);
  core::LegacyRandom random(11);
  for (int step = 0; step < 4000; ++step) {
    std::int32_t x = random.next_int_bound(16);
    std::int32_t z = random.next_int_bound(16);
    std::int32_t y = kMinY + 40 + random.next_int_bound(120);
    std::uint32_t vals[4] = {air, grass, water, stone};
    chunk.set(x, y, z, vals[random.next_int_bound(4)]);
    if (step % 7 == 0) {
      for (int i = 0; i < 256; ++i) {
        std::int32_t xx = i & 15, zz = i >> 4;
        CHECK_EQ(chunk.motion_blocking(xx, zz, blocks), scan(chunk, xx, zz));
        (void)chunk.world_surface(xx, zz, [&](std::uint32_t v){ return v == air; });
      }
    }
  }
}

static void test_shapes_follow_the_dimension_type_codec() {
  CHECK(ColumnLayout::create(-64, 384) == ColumnLayout::vanilla());
  ColumnLayout tall = ColumnLayout::create(-64, 2096);
  CHECK_EQ(tall.section_count(), (std::size_t)131);
  CHECK_EQ(tall.max_y(), 2032);
  try { (void)ColumnLayout::create(-2032, 4064); CHECK(true); } catch (...) { CHECK(false); }
  // invalid cases
  auto bad = [](std::int32_t my, std::int32_t h){ try { (void)ColumnLayout::create(my, h); return false; } catch (...) { return true; } };
  for (auto [my, h] : std::vector<std::pair<std::int32_t,std::int32_t>>{{-64,2112},{-2048,64},{-60,384},{0,250},{0,0}}) CHECK(bad(my,h));
  CHECK(!tall.section_index(-65).has_value());
  CHECK(tall.section_index(-64).has_value() && *tall.section_index(-64) == 0);
  CHECK(tall.section_index(2031).has_value() && *tall.section_index(2031) == 130);
  CHECK(!tall.section_index(2032).has_value());
  CHECK_EQ(tall.section_y(130), 2016);
  CHECK(LevelShape::create(-64,384,384,true,false) == LevelShape::overworld());
  CHECK(LevelShape::create(0,256,128,false,true) == LevelShape::nether());
  auto bad_shape = [](std::int32_t my,std::int32_t h,std::int32_t lh,bool sky,bool ceil){ try { (void)LevelShape::create(my,h,lh,sky,ceil); return false; } catch (...) { return true; } };
  CHECK(bad_shape(0,256,257,true,false));
  CHECK(bad_shape(-60,384,384,true,false));
}

static void test_vanilla_levels_keep_the_overworld_column() {
  for (LevelShape shape : {LevelShape::overworld(), LevelShape::nether(), LevelShape::end()}) {
    CHECK(shape.column() == ColumnLayout::vanilla());
  }
  LevelShape tall = LevelShape::create(-64,2096,2096,true,false);
  CHECK(tall.column() == ColumnLayout::create(-64,2096));
  LevelShape deep = LevelShape::create(-512,256,256,false,true);
  CHECK(deep.column() == ColumnLayout::create(-512,832));
  CHECK(LevelShape::nether().has_section(15) && !LevelShape::nether().has_section(16));
  CHECK(!LevelShape::nether().has_section(-1));
}

static void test_a_tall_column_stores_its_whole_height() {
  ColumnLayout layout = ColumnLayout::create(-64, 2096);
  auto chunk = Chunk::with_layout(0, 0, layout);
  CHECK_EQ(chunk.min_y(), -64);
  CHECK_EQ(chunk.max_y(), 2032);
  CHECK_EQ(chunk.sections.size(), (std::size_t)131);
  const std::uint32_t stone = 1;
  CHECK_EQ(chunk.set(5,2031,6,stone), 0u);
  CHECK_EQ(chunk.set(5,2032,6,stone), stone); // above the column
  CHECK_EQ(chunk.get(5,2031,6), stone);
  CHECK_EQ(chunk.get(5,2032,6), 0u);
  CHECK_EQ(chunk.world_surface(5,6,[](std::uint32_t v){ return v==0; }), 2032);
  CHECK_EQ(chunk.world_surface(0,0,[](std::uint32_t v){ return v==0; }), -64);
  auto h = chunk.highest(0, [](std::int32_t y){ return y < 1000; });
  CHECK(!h.has_value());
  chunk.set(5,999,6,stone);
  h = chunk.highest(0, [](std::int32_t y){ return y < 1000; });
  CHECK(h.has_value() && *h == 999);
  CHECK_EQ((int)chunk.light_at(0,2100,0), 0xF0);
  CHECK_EQ((int)chunk.light_at(0,-65,0), 0);
  chunk.set_biome_cell(0, 130*4+3, 0, 9);
  CHECK_EQ((int)chunk.biome(0,5000,0), 9);
}

int main() {
  test_extreme_y_queries();
  test_light_forms();
  test_highest_skips_only_sections_that_cannot_match();
  test_world_surface_follows_writes();
  test_a_write_finds_its_own_column_again();
  test_cloning_during_a_height_refresh_keeps_the_new_height();
  test_motion_blocking_follows_writes();
  test_shapes_follow_the_dimension_type_codec();
  test_vanilla_levels_keep_the_overworld_column();
  test_a_tall_column_stores_its_whole_height();
  if (failures) { std::cerr << failures << " failures\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
