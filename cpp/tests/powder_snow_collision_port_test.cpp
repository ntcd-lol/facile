#include "facile/world/powder_snow_collision.hpp"

#include <cstdint>
#include <iostream>

namespace {

using namespace facile::core;
using namespace facile::world;

struct TestWorld {
  using Error = int;

  PowderSnowEntity snapshot{};
  bool walkable = false;
  bool boots = false;
  int entity_error = 0;
  int walkable_error = 0;
  int boots_error = 0;
  int entity_queries = 0;
  int walkable_queries = 0;
  int boots_queries = 0;

  PowderSnowResult<PowderSnowEntity, Error> powder_snow_entity(EntityIdentity) {
    ++entity_queries;
    if (entity_error != 0) return PowderSnowResult<PowderSnowEntity, Error>::err(entity_error);
    return PowderSnowResult<PowderSnowEntity, Error>::ok(snapshot);
  }

  PowderSnowResult<bool, Error> powder_snow_walkable_tag(EntityIdentity) {
    ++walkable_queries;
    if (walkable_error != 0) return PowderSnowResult<bool, Error>::err(walkable_error);
    return PowderSnowResult<bool, Error>::ok(walkable);
  }

  PowderSnowResult<bool, Error> feet_are_leather_boots(EntityIdentity) {
    ++boots_queries;
    if (boots_error != 0) return PowderSnowResult<bool, Error>::err(boots_error);
    return PowderSnowResult<bool, Error>::ok(boots);
  }
};

}  // namespace

int main() {
  const EntityIdentity id{7};
  const BlockPos block{0, 0, 0};

  // 1. A walkable tag returns true without consulting boots, even for a living entity.
  {
    TestWorld world;
    world.walkable = true;
    world.boots = true;
    const auto result = can_walk_on_powder_snow(world, id, true);
    if (result.is_err() || !*result.value || world.walkable_queries != 1 || world.boots_queries != 0) {
      std::cerr << "walkable tag short-circuit\n";
      return 1;
    }
  }

  // 2. Boots only count for living entities.
  {
    TestWorld world;
    world.boots = true;
    const auto living = can_walk_on_powder_snow(world, id, true);
    const auto nonliving = can_walk_on_powder_snow(world, id, false);
    if (!*living.value || !nonliving.is_ok() || *nonliving.value || world.walkable_queries != 2 ||
        world.boots_queries != 1) {
      std::cerr << "living boots gate\n";
      return 2;
    }
  }

  // 3. Both callbacks propagate their error and stop query order.
  {
    TestWorld world;
    world.walkable_error = 7;
    const auto tag_error = can_walk_on_powder_snow(world, id, true);
    if (!tag_error.is_err() || *tag_error.error != 7 || world.boots_queries != 0) {
      std::cerr << "walkable tag error\n";
      return 3;
    }
    TestWorld boots_world;
    boots_world.boots_error = 9;
    const auto boots_error = can_walk_on_powder_snow(boots_world, id, true);
    if (!boots_error.is_err() || *boots_error.error != 9) {
      std::cerr << "boots error\n";
      return 3;
    }
  }

  // 4. Placement and entity-less contexts never query the world.
  {
    TestWorld world;
    world.entity_error = 4;
    auto placed = PowderSnowCollisionContext::for_entity(id, 1.0, false, true);
    placed.placement = true;
    const auto placement = powder_snow_collision_shape(world, block, placed);
    const auto no_entity = powder_snow_collision_shape(world, block, PowderSnowCollisionContext::empty());
    if (!placement.value->is_empty() || !no_entity.value->is_empty() || world.entity_queries != 0) {
      std::cerr << "empty contexts\n";
      return 4;
    }
  }

  // 5. Strict fall-distance threshold; the falling slab is cached by identity.
  {
    TestWorld world;
    world.snapshot.fall_distance = 2.5;
    const auto boundary =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, false));
    world.snapshot.fall_distance = 2.500001;
    const auto falling =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, false));
    const auto cached =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, false));
    if (!boundary.value->is_empty() || falling.is_err() || cached.is_err() ||
        falling.value->max(1) != static_cast<double>(0.9f) || falling.value->min(1) != 0.0 ||
        falling.value->max(0) != 1.0 || falling.value->max(2) != 1.0 ||
        !falling.value->same_identity(*cached.value)) {
      std::cerr << "falling shape\n";
      return 5;
    }
  }

  // 6. A falling block yields the block shape and skips walkability entirely.
  {
    TestWorld world;
    world.snapshot.falling_block = true;
    world.walkable_error = 6;
    const auto result =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, true));
    if (!result.value->is_block() || world.walkable_queries != 0 || world.boots_queries != 0) {
      std::cerr << "falling block short-circuit\n";
      return 6;
    }
  }

  // 7. Walkable entities need to be above the block and not descending.
  {
    TestWorld world;
    world.walkable = true;
    const auto above =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, true));
    const auto descending =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 1.0, true, true));
    const auto below =
        powder_snow_collision_shape(world, block, PowderSnowCollisionContext::for_entity(id, 0.99999, false, true));
    if (!above.value->is_block() || !descending.value->is_empty() || !below.value->is_empty()) {
      std::cerr << "height and descending gates\n";
      return 7;
    }
  }

  // 8. Leather boots only help when the context marks a living entity.
  {
    TestWorld living_world;
    living_world.boots = true;
    const auto living = powder_snow_collision_shape(
        living_world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, true));
    if (!living.value->is_block() || living_world.boots_queries != 1) {
      std::cerr << "living boots shape\n";
      return 8;
    }
    TestWorld other_world;
    other_world.boots = true;
    const auto other = powder_snow_collision_shape(
        other_world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, false));
    if (!other.value->is_empty() || other_world.boots_queries != 0) {
      std::cerr << "nonliving boots shape\n";
      return 8;
    }
  }

  // 9. World errors stop the shape query at the callback that failed.
  {
    TestWorld entity_world;
    entity_world.entity_error = 11;
    const auto entity_failure = powder_snow_collision_shape(
        entity_world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, true));
    if (!entity_failure.is_err() || *entity_failure.error != 11 || entity_world.walkable_queries != 0) {
      std::cerr << "entity snapshot error\n";
      return 9;
    }
    TestWorld tag_world;
    tag_world.walkable_error = 13;
    const auto tag_failure = powder_snow_collision_shape(
        tag_world, block, PowderSnowCollisionContext::for_entity(id, 1.0, false, true));
    if (!tag_failure.is_err() || *tag_failure.error != 13) {
      std::cerr << "shape walkable error\n";
      return 9;
    }
  }

  std::cout << "ok\n";
  return 0;
}
