#pragma once

#include "facile/core/position.hpp"
#include "facile/core/shape.hpp"
#include "facile/core/vec3.hpp"

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

namespace facile::world {

// Subset of entity_obstruction::EntityIdentity needed by these queries.
struct EntityIdentity {
  std::uint64_t value = 0;
  friend constexpr bool operator==(const EntityIdentity&, const EntityIdentity&) = default;
};

struct PowderSnowEntity {
  double fall_distance = 0.0;
  bool falling_block = false;
};

// Rust Result<T, E>: callbacks report failure through this instead of throwing.
template <class T, class E>
struct PowderSnowResult {
  std::optional<T> value;
  std::optional<E> error;

  static PowderSnowResult ok(T result) {
    PowderSnowResult r;
    r.value.emplace(std::move(result));
    return r;
  }
  static PowderSnowResult err(E failure) {
    PowderSnowResult r;
    r.error.emplace(std::move(failure));
    return r;
  }

  [[nodiscard]] bool is_ok() const { return value.has_value(); }
  [[nodiscard]] bool is_err() const { return error.has_value(); }
  [[nodiscard]] T& operator*() { return *value; }
  [[nodiscard]] const T& operator*() const { return *value; }
  [[nodiscard]] T* operator->() { return &*value; }
  [[nodiscard]] const T* operator->() const { return &*value; }
};

// Port of the PowderSnowWorld trait: the world supplies entity snapshots and
// walkability, while this header owns query order and shape selection.
template <class World>
concept PowderSnowWorld = requires(World& world, EntityIdentity entity) {
  typename World::Error;
  { world.powder_snow_entity(entity) } -> std::same_as<PowderSnowResult<PowderSnowEntity, typename World::Error>>;
  { world.powder_snow_walkable_tag(entity) } -> std::same_as<PowderSnowResult<bool, typename World::Error>>;
  { world.feet_are_leather_boots(entity) } -> std::same_as<PowderSnowResult<bool, typename World::Error>>;
};

// Self-contained subset of CollisionContext used by powder snow. Rust keeps
// these fields private; bottom_y == nullopt mirrors Height::Default.
struct PowderSnowCollisionContext {
  std::optional<double> bottom_y;
  bool descending = false;
  bool placement = false;
  std::optional<EntityIdentity> entity_id;
  bool living = false;

  [[nodiscard]] static PowderSnowCollisionContext empty() { return {}; }

  [[nodiscard]] static PowderSnowCollisionContext for_entity(EntityIdentity entity, double y, bool descending_,
                                                             bool living_) {
    PowderSnowCollisionContext context;
    context.bottom_y = y;
    context.descending = descending_;
    context.entity_id = entity;
    context.living = living_;
    return context;
  }

  [[nodiscard]] std::optional<EntityIdentity> entity() const { return entity_id; }
  [[nodiscard]] std::optional<EntityIdentity> living_entity() const {
    return living && entity_id ? entity_id : std::nullopt;
  }
  [[nodiscard]] bool is_placement() const { return placement; }
  [[nodiscard]] bool is_descending() const { return descending; }
  [[nodiscard]] bool is_above(const core::VoxelShape& shape, const core::BlockPos& position, bool fallback) const {
    if (!bottom_y) return fallback;
    const double epsilon = static_cast<double>(1.0e-5f);
    return *bottom_y > static_cast<double>(position.y) + shape.max(1) - epsilon;
  }
};

// A full CollisionContext port can be substituted without changing the functions.
template <class Context>
concept PowderSnowCollisionContextLike = requires(const Context& context, const core::VoxelShape& shape,
                                                 const core::BlockPos& position) {
  { context.is_placement() } -> std::convertible_to<bool>;
  { context.entity() } -> std::convertible_to<std::optional<EntityIdentity>>;
  { context.living_entity() } -> std::convertible_to<std::optional<EntityIdentity>>;
  { context.is_descending() } -> std::convertible_to<bool>;
  { context.is_above(shape, position, false) } -> std::convertible_to<bool>;
};

namespace powder_snow_detail {
// OnceLock equivalent: lazy, thread-safe initialization and a shared identity.
[[nodiscard]] inline core::VoxelShape falling_shape() {
  static const core::VoxelShape shape = [] {
    const core::Vec3 origin = core::Vec3::zero();
    const auto made = core::VoxelShape::from_box(
        core::AABB{origin.x, origin.y, origin.z, 1.0, static_cast<double>(0.9f), 1.0});
    if (!made.is_ok()) std::abort();  // Rust expect("bounded falling powder snow shape")
    return *made;
  }();
  return shape;
}
}  // namespace powder_snow_detail

template <PowderSnowWorld World>
[[nodiscard]] PowderSnowResult<bool, typename World::Error> can_walk_on_powder_snow(World& world,
                                                                                   EntityIdentity entity,
                                                                                   bool living) {
  using Result = PowderSnowResult<bool, typename World::Error>;
  const auto tag = world.powder_snow_walkable_tag(entity);
  if (tag.is_err()) return Result::err(*tag.error);
  if (*tag.value) return Result::ok(true);
  if (living) return world.feet_are_leather_boots(entity);
  return Result::ok(false);
}

template <PowderSnowWorld World, PowderSnowCollisionContextLike Context>
[[nodiscard]] PowderSnowResult<core::VoxelShape, typename World::Error>
powder_snow_collision_shape(World& world, const core::BlockPos& position, const Context& context) {
  using Result = PowderSnowResult<core::VoxelShape, typename World::Error>;
  if (context.is_placement()) return Result::ok(core::VoxelShape::empty());
  const auto maybe_entity = context.entity();
  if (!maybe_entity) return Result::ok(core::VoxelShape::empty());
  const EntityIdentity entity = *maybe_entity;

  const auto snapshot = world.powder_snow_entity(entity);
  if (snapshot.is_err()) return Result::err(*snapshot.error);
  if (snapshot.value->fall_distance > 2.5) return Result::ok(powder_snow_detail::falling_shape());
  if (snapshot.value->falling_block) return Result::ok(core::VoxelShape::block());

  const auto walk = can_walk_on_powder_snow(world, entity, context.living_entity().has_value());
  if (walk.is_err()) return Result::err(*walk.error);
  if (*walk.value && context.is_above(core::VoxelShape::block(), position, false) && !context.is_descending()) {
    return Result::ok(core::VoxelShape::block());
  }
  return Result::ok(core::VoxelShape::empty());
}

}  // namespace facile::world
