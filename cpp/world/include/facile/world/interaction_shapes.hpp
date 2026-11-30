#pragma once

// Port of horizon-world/src/interaction_shapes.rs (26.3).
// CachedCollisionShapes is the self-contained subset of CachedCollisionRegistry
// this table uses: state -> shape mapping, canonical identities and validation.
// Context-shape rows are validated but not retained (this file never reads them).

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/block_box_iter.hpp"
#include "facile/core/nbt.hpp"
#include "facile/core/position.hpp"
#include "facile/core/shape.hpp"
#include "facile/core/vec3.hpp"
#include "facile/world/block_state.hpp"

namespace facile::world {

// horizon_core::version::DATA_VERSION for 26.3.
inline constexpr std::int32_t kInteractionDataVersion = 5023;

using NbtTag = core::nbt::Tag;
using NbtList = core::nbt::List;

struct BlockStateId {
  std::uint32_t value = 0;
  constexpr explicit BlockStateId(std::uint32_t id) : value(id) {}
  friend constexpr bool operator==(const BlockStateId&, const BlockStateId&) = default;
};

// Non-owning view of the registry; the Rust lifetime parameter is the caller's
// duty here. Only state identities and the state count are needed by the table.
class BlockRegistryView {
 public:
  explicit BlockRegistryView(std::vector<BlockState> states) : states_(std::move(states)) {}
  [[nodiscard]] std::size_t len() const { return states_.size(); }
  [[nodiscard]] const BlockState* state(BlockStateId id) const {
    return id.value < states_.size() ? &states_[id.value] : nullptr;
  }

 private:
  std::vector<BlockState> states_;
};

namespace detail {

[[nodiscard]] inline std::runtime_error invalid(std::string message) {
  return std::runtime_error(std::move(message));
}

[[nodiscard]] inline std::string shape_error_message(core::ShapeError error) {
  switch (error) {
  case core::ShapeError::InvalidCoordinates: return "invalid collision coordinates";
  case core::ShapeError::InvalidOccupancy: return "invalid collision occupancy";
  case core::ShapeError::TooLarge: return "collision shape too large";
  case core::ShapeError::UnboundedBoolean: return "unbounded collision boolean";
  case core::ShapeError::InvalidBounds: return "invalid collision discrete extrema";
  }
  return "invalid collision shape";
}

[[nodiscard]] inline std::vector<std::uint64_t> shape_bits(std::span<const double> values) {
  std::vector<std::uint64_t> bits;
  bits.reserve(values.size());
  for (double value : values) bits.push_back(std::bit_cast<std::uint64_t>(value));
  return bits;
}

struct GridKey {
  std::array<std::vector<std::uint64_t>, 3> coords;
  std::vector<std::uint8_t> occupied;
  bool cube = false;
  std::uint8_t axes = 0;
  std::array<std::int32_t, 3> min{};
  std::array<std::int32_t, 3> max{};

  [[nodiscard]] friend bool operator<(const GridKey& a, const GridKey& b) {
    return std::tie(a.coords, a.occupied, a.cube, a.axes, a.min, a.max) <
           std::tie(b.coords, b.occupied, b.cube, b.axes, b.min, b.max);
  }
};

[[nodiscard]] inline core::VoxelShape unwrap_shape(const core::ShapeResult<core::VoxelShape>& result) {
  if (!result.is_ok()) throw invalid(shape_error_message(*result.error));
  return *result.value;
}

} // namespace detail

class CachedCollisionShapes {
 public:
  [[nodiscard]] static CachedCollisionShapes from_nbt(const NbtTag& tag, const BlockRegistryView& registry) {
    CachedCollisionShapes result;
    result.registry_ = &registry;
    check_states(tag, registry);

    const NbtTag* version = tag.get("DataVersion");
    const auto* version_value = version ? std::get_if<std::int32_t>(&version->value) : nullptr;
    if (!version_value || *version_value != kInteractionDataVersion) {
      throw detail::invalid("collision DataVersion mismatch");
    }
    const NbtTag* entries_tag = tag.get("shapes");
    const NbtList* entries = entries_tag ? entries_tag->as_list() : nullptr;
    if (!entries) throw detail::invalid("missing collision shapes");
    if (entries->size() > registry.len() * 10) throw detail::invalid("too many cached collision shapes");

    std::array<bool, 3> seen_canonical{false, false, false};
    std::map<detail::GridKey, core::VoxelShape> grids;
    for (const NbtTag& entry : *entries) {
      std::uint8_t canonical = 0;
      if (const NbtTag* canonical_tag = entry.get("canonical")) {
        const auto* value = std::get_if<std::int8_t>(&canonical_tag->value);
        if (!value || *value < 0 || *value > 2) throw detail::invalid("invalid canonical collision identity");
        canonical = static_cast<std::uint8_t>(*value);
      } else {
        result.canonical_identities_ = false;
      }
      if (canonical != 0) {
        if (seen_canonical[canonical]) throw detail::invalid("duplicate canonical collision identity");
        seen_canonical[canonical] = true;
      }

      std::array<std::vector<double>, 3> coords;
      detail::GridKey key;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        static constexpr const char* names[3] = {"x", "y", "z"};
        const NbtTag* axis_tag = entry.get(names[axis]);
        const auto* bits = axis_tag ? std::get_if<std::vector<std::int64_t>>(&axis_tag->value) : nullptr;
        if (!bits) throw detail::invalid("missing collision coordinates");
        for (std::int64_t bit : *bits) {
          const auto wide = static_cast<std::uint64_t>(bit);
          coords[axis].push_back(std::bit_cast<double>(wide));
          key.coords[axis].push_back(wide);
        }
      }

      const NbtTag* occupied_tag = entry.get("occupied");
      const auto* occupied_bits = occupied_tag ? std::get_if<std::vector<std::uint8_t>>(&occupied_tag->value) : nullptr;
      if (!occupied_bits) throw detail::invalid("missing collision occupancy");
      std::vector<bool> occupied;
      for (std::uint8_t bit : *occupied_bits) {
        if (bit != 0 && bit != 1) throw detail::invalid("invalid collision occupancy");
        occupied.push_back(bit != 0);
      }
      key.occupied = *occupied_bits;

      const NbtTag* axes_tag = entry.get("cube_axes");
      const auto* axes_value = axes_tag ? std::get_if<std::int8_t>(&axes_tag->value) : nullptr;
      if (!axes_value || *axes_value < 0 || *axes_value > 7) {
        throw detail::invalid("invalid cube-coordinate metadata");
      }
      const std::uint8_t cube_axes = static_cast<std::uint8_t>(*axes_value);
      const std::array<bool, 3> coordinate_cubes{(cube_axes & 1) != 0, (cube_axes & 2) != 0, (cube_axes & 4) != 0};

      key.min = discrete_bounds(entry, "discrete_min");
      key.max = discrete_bounds(entry, "discrete_max");

      const NbtTag* cube_tag = entry.get("cube");
      const auto* cube_value = cube_tag ? std::get_if<std::int8_t>(&cube_tag->value) : nullptr;
      if (!cube_value || (*cube_value != 0 && *cube_value != 1)) throw detail::invalid("invalid collision cube flag");
      const bool cube = *cube_value != 0;
      key.cube = cube;
      key.axes = cube_axes;

      core::VoxelShape shape;
      if (const auto existing = grids.find(key); existing != grids.end()) {
        shape = existing->second.fresh_identity();
      } else {
        if (!cube) {
          shape = detail::unwrap_shape(core::VoxelShape::from_mixed_grid(coords, occupied, coordinate_cubes));
        } else {
          if (cube_axes != 7) throw detail::invalid("cube shape has array-coordinate metadata");
          const std::array<std::size_t, 3> sizes{
              coords[0].empty() ? 0 : coords[0].size() - 1,
              coords[1].empty() ? 0 : coords[1].size() - 1,
              coords[2].empty() ? 0 : coords[2].size() - 1};
          core::VoxelShape built = detail::unwrap_shape(core::VoxelShape::from_cube(sizes, occupied));
          for (std::size_t axis = 0; axis < 3; ++axis) {
            if (detail::shape_bits(built.coordinates(axis)) != key.coords[axis]) {
              throw detail::invalid("cube collision coordinates differ");
            }
          }
          shape = std::move(built);
        }
        shape = detail::unwrap_shape(shape.with_discrete_bounds(key.min, key.max));
      }

      if (canonical != 0) {
        const core::VoxelShape& reference =
            canonical == 1 ? core::VoxelShape::empty_ref() : core::VoxelShape::block_ref();
        const std::size_t expected = canonical == 2 ? 1u : 0u;
        bool matches = cube == reference.is_cube() && coordinate_cubes == reference.cube_coordinate_axes() &&
                       occupied == std::vector<bool>(expected, true) &&
                       key.min == std::array<std::int32_t, 3>{0, 0, 0} &&
                       key.max == std::array<std::int32_t, 3>{static_cast<std::int32_t>(expected),
                                                              static_cast<std::int32_t>(expected),
                                                              static_cast<std::int32_t>(expected)};
        if (matches) {
          for (std::size_t axis = 0; axis < 3; ++axis) {
            if (detail::shape_bits(reference.coordinates(axis)) != key.coords[axis]) {
              matches = false;
              break;
            }
          }
        }
        if (!matches) throw detail::invalid("canonical collision identity has different geometry");
        shape = reference;
      }
      grids.emplace(key, shape);
      result.shapes_.push_back(std::move(shape));
    }

    const NbtTag* mapping_tag = tag.get("cached_shapes");
    const auto* mapping = mapping_tag ? std::get_if<std::vector<std::int32_t>>(&mapping_tag->value) : nullptr;
    if (!mapping || mapping->size() != registry.len()) throw detail::invalid("invalid cached shape mapping");
    for (std::int32_t id : *mapping) {
      if (id < -1 || static_cast<std::int64_t>(id) >= static_cast<std::int64_t>(result.shapes_.size())) {
        throw detail::invalid("invalid cached shape mapping");
      }
    }
    result.state_shapes_ = *mapping;
    result.grid_count_ = grids.size();
    check_context_shapes(tag, registry, result.shapes_.size());
    return result;
  }

  [[nodiscard]] const BlockRegistryView& registry() const { return *registry_; }
  [[nodiscard]] bool has_canonical_identities() const { return canonical_identities_; }
  [[nodiscard]] std::size_t shape_count() const { return shapes_.size(); }
  [[nodiscard]] std::size_t unique_grid_count() const { return grid_count_; }
  [[nodiscard]] std::size_t cached_state_count() const {
    return static_cast<std::size_t>(std::count_if(state_shapes_.begin(), state_shapes_.end(),
                                                  [](std::int32_t id) { return id >= 0; }));
  }

  // nullptr means vanilla must call block behavior; it does not mean air.
  [[nodiscard]] const core::VoxelShape* cached_shape(BlockStateId state) const {
    if (state.value >= state_shapes_.size()) throw detail::invalid("collision state outside registry");
    const std::int32_t id = state_shapes_[state.value];
    return id < 0 ? nullptr : &shapes_[static_cast<std::size_t>(id)];
  }

 private:
  [[nodiscard]] static std::array<std::int32_t, 3> discrete_bounds(const NbtTag& entry, const char* name) {
    const NbtTag* tag = entry.get(name);
    const auto* values = tag ? std::get_if<std::vector<std::int32_t>>(&tag->value) : nullptr;
    if (!values || values->size() != 3) throw detail::invalid("invalid collision discrete extrema length");
    return {(*values)[0], (*values)[1], (*values)[2]};
  }

  static void check_states(const NbtTag& tag, const BlockRegistryView& registry) {
    const NbtTag* states_tag = tag.get("states");
    const NbtList* states = states_tag ? states_tag->as_list() : nullptr;
    if (!states) throw detail::invalid("missing collision state identities");
    if (states->size() != registry.len()) throw detail::invalid("collision registry size mismatch");
    for (std::size_t id = 0; id < states->size(); ++id) {
      BlockState parsed;
      try {
        parsed = BlockState::from_nbt((*states)[id]);
      } catch (const std::exception&) {
        throw detail::invalid("collision state identities differ");
      }
      const BlockState* expected = registry.state(BlockStateId(static_cast<std::uint32_t>(id)));
      if (!expected || !(*expected == parsed)) throw detail::invalid("collision state identities differ");
    }
  }

  static void check_context_shapes(const NbtTag& tag, const BlockRegistryView& registry, std::size_t shape_count) {
    const NbtTag* rows_tag = tag.get("context_shapes");
    if (!rows_tag) return;
    const NbtList* rows = rows_tag->as_list();
    if (!rows) throw detail::invalid("context shapes is not a list");
    if (rows->size() > registry.len()) throw detail::invalid("too many context shape rows");
    static constexpr const char* keys[9] = {"outline_item",    "outline_player",  "outline_living",
                                            "outline_other",   "collision_item",  "collision_player",
                                            "collision_living", "collision_other", "interaction"};
    std::set<std::uint32_t> seen_states;
    for (const NbtTag& row : *rows) {
      const NbtTag* state_tag = row.get("state");
      const auto* state = state_tag ? std::get_if<std::int32_t>(&state_tag->value) : nullptr;
      if (!state || *state < 0 || static_cast<std::size_t>(*state) >= registry.len()) {
        throw detail::invalid("context shape state outside registry");
      }
      const auto* fields = row.as_compound();
      if (!fields) throw detail::invalid("context shape row is not a compound");
      for (const auto& field : *fields) {
        const std::string& key = field.first;
        if (key != "state" && std::find(std::begin(keys), std::end(keys), key) == std::end(keys)) {
          throw detail::invalid("unknown context shape field");
        }
      }
      bool any = false;
      for (const char* key : keys) {
        const NbtTag* id_tag = row.get(key);
        if (!id_tag) continue;
        const auto* id = std::get_if<std::int32_t>(&id_tag->value);
        if (!id || *id < 0 || static_cast<std::size_t>(*id) >= shape_count) {
          throw detail::invalid("context shape reference outside shapes");
        }
        any = true;
      }
      if (!any || !seen_states.insert(static_cast<std::uint32_t>(*state)).second) {
        throw detail::invalid("empty or duplicate context shape row");
      }
    }
  }

  const BlockRegistryView* registry_ = nullptr;
  std::vector<core::VoxelShape> shapes_;
  std::vector<std::int32_t> state_shapes_;
  std::size_t grid_count_ = 0;
  bool canonical_identities_ = true;
};

class InteractionShapes {
 public:
  [[nodiscard]] static InteractionShapes from_nbt(const NbtTag& tag, const BlockRegistryView& registry) {
    const NbtTag* kind = tag.get("kind");
    const auto* kind_value = kind ? std::get_if<std::string>(&kind->value) : nullptr;
    if (!kind_value || *kind_value != "interaction") throw detail::invalid("not an interaction shape table");
    CachedCollisionShapes shapes = CachedCollisionShapes::from_nbt(tag, registry);
    if (!shapes.has_canonical_identities() || shapes.cached_state_count() != registry.len()) {
      throw detail::invalid("interaction shape table must bind every state with canonical identities");
    }
    return InteractionShapes(registry, std::move(shapes));
  }

  [[nodiscard]] const BlockRegistryView& registry() const { return *registry_; }
  [[nodiscard]] const core::VoxelShape& shape(BlockStateId state) const {
    const core::VoxelShape* found = shapes_.cached_shape(state);
    if (!found) throw detail::invalid("missing interaction shape");
    return *found;
  }

 private:
  InteractionShapes(const BlockRegistryView& registry, CachedCollisionShapes shapes)
      : registry_(&registry), shapes_(std::move(shapes)) {}

  const BlockRegistryView* registry_;
  CachedCollisionShapes shapes_;
};

// BlockGetter.clipWithInteractionOverride: keep the outline's point and inside
// flag; only an earlier interaction entry changes the face. Both inputs are
// decomposed local boxes.
[[nodiscard]] inline std::optional<core::BlockHit> clip_with_interaction_override(
    const std::vector<core::AABB>& outline, const std::vector<core::AABB>& interaction, const core::Vec3& start,
    const core::Vec3& end, const core::BlockPos& block) {
  std::optional<core::BlockHit> hit = core::clip_boxes(outline, start, end, block);
  if (!hit) return std::nullopt;
  const std::optional<core::BlockHit> other = core::clip_boxes(interaction, start, end, block);
  if (other && other->location.distance_squared(start) < hit->location.distance_squared(start)) {
    hit->direction = other->direction;
  }
  return hit;
}

} // namespace facile::world
