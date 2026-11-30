#include "facile/world/fluid_occupancy.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace facile::world;
using facile::core::AABB;

struct TestRegistry {
  std::vector<BlockState> states;

  [[nodiscard]] std::size_t size() const { return states.size(); }
  [[nodiscard]] const BlockState& state(BlockStateId id) const { return states.at(id); }
};

struct TestSection {
  const TestRegistry* owner = nullptr;
  std::array<BlockStateId, 4096> cells{};

  [[nodiscard]] const TestRegistry* registry() const { return owner; }

  template <class Predicate>
  [[nodiscard]] bool any_state(Predicate&& predicate) const {
    for (BlockStateId id : cells) {
      if (predicate(id)) return true;
    }
    return false;
  }

  [[nodiscard]] FluidResult<BlockStateId, FluidDataError> get(std::size_t index) const {
    if (index >= cells.size()) {
      return FluidResult<BlockStateId, FluidDataError>::err(fluid_data_error("section index out of bounds"));
    }
    return FluidResult<BlockStateId, FluidDataError>::ok(cells[index]);
  }
};

struct TestWorldError {
  std::string message;
  [[nodiscard]] const char* what() const { return message.c_str(); }
};

struct TestWorld {
  using Error = TestWorldError;
  using Chunk = int;
  using Section = TestSection;

  const TestRegistry* owner = nullptr;
  std::map<std::pair<int, int>, Chunk> chunk_ids;
  std::vector<std::vector<Section>> sections;
  std::int32_t minimum_section = -1;
  std::int32_t maximum_section = 0;
  int min_y_calls = 0;
  int max_y_calls = 0;

  [[nodiscard]] FluidResult<std::int32_t, Error> minimum_section_y() {
    return FluidResult<std::int32_t, Error>::ok(minimum_section);
  }
  [[nodiscard]] FluidResult<std::int32_t, Error> maximum_section_y() {
    return FluidResult<std::int32_t, Error>::ok(maximum_section);
  }
  [[nodiscard]] FluidResult<Chunk, Error> chunk(std::int32_t x, std::int32_t z) {
    const auto it = chunk_ids.find({x, z});
    if (it == chunk_ids.end()) return FluidResult<Chunk, Error>::err(Error{"missing chunk"});
    return FluidResult<Chunk, Error>::ok(it->second);
  }
  [[nodiscard]] FluidResult<const Section&, Error> section(Chunk handle, std::int32_t y) {
    if (y < minimum_section || y > maximum_section) {
      return FluidResult<const Section&, Error>::err(Error{"missing section"});
    }
    auto& list = sections.at(static_cast<std::size_t>(handle));
    return FluidResult<const Section&, Error>::ok(list[static_cast<std::size_t>(y - minimum_section)]);
  }
  [[nodiscard]] FluidResult<std::int32_t, Error> minimum_y() {
    ++min_y_calls;
    return FluidResult<std::int32_t, Error>::ok(-16);
  }
  [[nodiscard]] FluidResult<std::int32_t, Error> maximum_y() {
    ++max_y_calls;
    return FluidResult<std::int32_t, Error>::ok(15);
  }
};

bool check(bool condition, const char* label) {
  if (!condition) std::cerr << "FAIL: " << label << '\n';
  return condition;
}

} // namespace

int main() {
  using WorldChunk = TestWorld::Chunk;
  TestRegistry registry{{BlockState{"minecraft:air", {}},
                         BlockState{"minecraft:water", {{"level", "0"}}},
                         BlockState{"minecraft:lava", {{"level", "0"}}},
                         BlockState{"minecraft:stone", {}},
                         BlockState{"minecraft:oak_log", {{"waterlogged", "true"}}},
                         BlockState{"minecraft:water", {{"level", "4"}}},
                         BlockState{"minecraft:kelp", {}}}};
  auto made = FluidPresence<TestRegistry>::create(registry);
  if (made.is_err()) {
    std::cerr << "FAIL: presence creation: " << made.error().message << '\n';
    return 1;
  }
  const auto presence = made.value();
  TestRegistry other{{BlockState{"minecraft:air", {}}}};

  TestWorld world;
  world.owner = &registry;
  const auto add_chunk = [&world, &registry](std::int32_t x, std::int32_t z) {
    const WorldChunk handle = static_cast<WorldChunk>(world.sections.size());
    world.chunk_ids[{x, z}] = handle;
    world.sections.emplace_back(2);
    for (auto& section : world.sections.back()) section.owner = &registry;
    return handle;
  };
  add_chunk(0, 0);  // dry, chunk (0, 0)
  const WorldChunk wet = add_chunk(1, 0);
  add_chunk(-1, -1);
  const WorldChunk mismatched = add_chunk(3, 0);
  world.sections[static_cast<std::size_t>(wet)][1].cells[0] = 1; // (16, 0, 0)
  world.sections[2][0].cells[0] = 1;                              // (-16, -16, -16), section -1
  world.sections[static_cast<std::size_t>(mismatched)][1].owner = &other;

  using Error = FluidOccupancyError<TestWorldError>;
  constexpr auto kNonFinite = Error::Kind::NonFiniteBounds;
  constexpr auto kData = Error::Kind::Data;
  constexpr auto kWorld = Error::Kind::World;

  int failures = 0;

  const auto air = presence.has_fluid(0);
  const auto water = presence.has_fluid(1);
  const auto lava = presence.has_fluid(2);
  const auto stone = presence.has_fluid(3);
  const auto log = presence.has_fluid(4);
  const auto flowing = presence.has_fluid(5);
  const auto kelp_state = presence.has_fluid(6);
  failures += !check(air.is_ok() && !air.value() && water.value() && lava.value() && !stone.value() &&
                         log.value() && flowing.value() && kelp_state.value(),
                     "presence table");

  const auto outside = presence.has_fluid(999);
  failures += !check(outside.is_err() && outside.error().message == "fluid presence state outside registry",
                     "presence out of range");

  const auto source = FluidState::from_block(BlockState{"minecraft:lava", {{"level", "0"}}});
  const auto level4 = FluidState::from_block(BlockState{"minecraft:water", {{"level", "4"}}});
  const auto level8 = FluidState::from_block(BlockState{"minecraft:water", {{"level", "8"}}});
  failures += !check(source.value() == FluidState{FluidKind::Lava, 8, false} &&
                         level4.value() == FluidState{FluidKind::FlowingWater, 4, false} &&
                         level8.value() == FluidState{FluidKind::FlowingWater, 8, true},
                     "fluid levels");

  const auto kelp = FluidState::from_block(BlockState{"minecraft:kelp", {}});
  const auto bad_property = FluidState::from_block(BlockState{"minecraft:stone", {{"waterlogged", "bogus"}}});
  failures += !check(kelp.value() == FluidState::WATER && bad_property.is_err() &&
                         bad_property.error().message == "invalid waterlogged block property",
                     "water plant and bad property");

  const auto found = contains_any_liquid(world, presence, AABB{16, 0, 0, 16.9, 0.9, 0.9}, 3);
  const auto starved = contains_any_liquid(world, presence, AABB{16, 0, 0, 16.9, 0.9, 0.9}, 2);
  failures += !check(found.is_ok() && found.value() && starved.is_err() &&
                         starved.error().kind == Error::Kind::BudgetExceeded &&
                         starved.error().message() == "fluid query budget exceeded",
                     "liquid hit and budget exhaustion");

  world.min_y_calls = 0;
  world.max_y_calls = 0;
  const auto dry = contains_any_liquid(world, presence, AABB{0, 0, 0, 0.9, 0.9, 0.9}, 2);
  const int min_calls = world.min_y_calls;
  const int max_calls = world.max_y_calls;
  world.min_y_calls = 0;
  world.max_y_calls = 0;
  const auto dry_starved = contains_any_liquid(world, presence, AABB{0, 0, 0, 0.9, 0.9, 0.9}, 1);
  failures += !check(dry.is_ok() && !dry.value() && min_calls == 1 && max_calls == 1 && dry_starved.is_err() &&
                         dry_starved.error().message() == "fluid query budget exceeded",
                     "dry palette and height guards");

  const auto cross_chunk = contains_any_liquid(world, presence, AABB{0, 0, 0, 16.9, 0.9, 0.9}, 5);
  failures += !check(cross_chunk.is_ok() && cross_chunk.value(), "cross-chunk scan");

  const auto negative = contains_any_liquid(world, presence, AABB{-16, -16, -16, -15.1, -15.1, -15.1}, 3);
  failures += !check(negative.is_ok() && negative.value(), "negative section coordinates");

  const auto mismatch = contains_any_liquid(world, presence, AABB{48, 0, 0, 48.9, 0.9, 0.9}, 2);
  const auto missing = contains_any_liquid(world, presence, AABB{80, 0, 0, 80.9, 0.9, 0.9}, 10);
  failures += !check(mismatch.is_err() && mismatch.error().kind == kData &&
                         mismatch.error().message() == "fluid query section registry mismatch" &&
                         missing.is_err() && missing.error().kind == kWorld &&
                         missing.error().message() == "missing chunk",
                     "registry mismatch and world error");

  const auto non_finite = contains_any_liquid(
      world, presence, AABB{std::numeric_limits<double>::quiet_NaN(), 0, 0, 1, 1, 1}, 100);
  failures += !check(non_finite.is_err() && non_finite.error().kind == kNonFinite &&
                         non_finite.error().message() == "nonfinite fluid query bounds",
                     "non-finite bounds");

  if (failures != 0) return 1;
  std::cout << "ok\n";
  return 0;
}
