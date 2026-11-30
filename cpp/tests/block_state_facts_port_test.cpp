#include "facile/client/block_state_facts.hpp"

#include <iostream>
#include <unordered_map>

using namespace facile::client::block_state_facts;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::cerr << "FAIL: " << msg << " (" << __LINE__ << ")\n"; ++failures; } } while(0)

int main() {
  // Texture lookup math faithful to BlockStates::texture: layer = array*split + layer
  std::unordered_map<std::uint32_t, std::string> tex;
  tex[0] = "block/stone";
  tex[65] = "block/grass_block_top"; // array 1, split 64, layer 1
  tex[128] = "block/dirt";
  TextureLookup lookup(tex, 64);
  CHECK(lookup.split() == 64, "split");
  auto t0 = lookup.texture({0, 0});
  CHECK(t0 && *t0 == "block/stone", "array0 layer0");
  auto t1 = lookup.texture({1, 1});
  CHECK(t1 && *t1 == "block/grass_block_top", "array1 layer1");
  auto t2 = lookup.texture({2, 0});
  CHECK(t2 && *t2 == "block/dirt", "array2 layer0");
  CHECK(!lookup.texture({3, 0}).has_value(), "missing");
  // overflow guard
  CHECK(!lookup.texture({0xFFFFFFFFu, 1}).has_value(), "overflow");

  CHECK(TextureLookup::normalize_texture_name("minecraft:block/grass_block_top") == "block/grass_block_top", "strip minecraft:");
  CHECK(TextureLookup::normalize_texture_name("mymod:block/gear") == "mymod:block/gear", "keep mod ns");

  // BlockStateFacts struct
  BlockStateFacts grass;
  grass.name = "minecraft:grass_block";
  grass.air = false;
  grass.invisible = false;
  grass.waterlogged = false;
  grass.emission = 0;
  grass.outline = {{0.0,0.0,0.0,1.0,1.0,1.0}};
  grass.map_color = 0x7FB238u;
  grass.collides = true;
  CHECK(grass.name == "minecraft:grass_block", "name");
  CHECK(!grass.air && !grass.invisible && grass.collides, "flags");
  CHECK(grass.map_color && *grass.map_color == 0x7FB238u, "map color");
  CHECK(grass.outline.size() == 1 && grass.outline[0][3] == 1.0, "outline");

  BlockStateFacts air;
  air.name = "minecraft:air";
  air.air = true;
  air.invisible = true;
  air.collides = false;
  CHECK(air.air && air.invisible && !air.collides, "air flags");
  CHECK(!air.map_color.has_value(), "air no color");

  if (failures == 0) { std::cout << "ok\n"; return 0; }
  std::cerr << failures << " failures\n";
  return 1;
}
