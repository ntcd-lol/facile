#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "facile/core/position.hpp"
#include "facile/core/vec3.hpp"
#include "facile/world/block_state.hpp"

namespace facile::world {

using BlockStateId = std::uint32_t;

// Rust Result<T, E>, including reference T (world.section's &BlockSection).
template <class T, class E>
class FluidResult {
 public:
  using stored_type = std::conditional_t<std::is_reference_v<T>,
                                         std::reference_wrapper<std::remove_reference_t<T>>, T>;

  [[nodiscard]] static FluidResult ok(T value) {
    FluidResult result;
    result.value_.emplace(std::forward<T>(value));
    return result;
  }
  [[nodiscard]] static FluidResult err(E error) {
    FluidResult result;
    result.error_.emplace(std::move(error));
    return result;
  }
  [[nodiscard]] bool is_ok() const { return value_.has_value(); }
  [[nodiscard]] bool is_err() const { return error_.has_value(); }
  [[nodiscard]] T value() const {
    if constexpr (std::is_reference_v<T>) return value_->get();
    else return *value_;
  }
  [[nodiscard]] E& error() { return *error_; }
  [[nodiscard]] const E& error() const { return *error_; }

 private:
  std::optional<stored_type> value_;
  std::optional<E> error_;
};

// io::Error in the Rust source: a message, with no separate error code.
struct FluidDataError {
  std::string message;
};

[[nodiscard]] inline FluidDataError fluid_data_error(std::string message) {
  return FluidDataError{std::move(message)};
}

// FluidKind/FluidState subset used by FluidState::from_block, which decides
// whether a block state holds a liquid (fluid.rs values, mod table omitted).
enum class FluidKind : std::uint8_t {
  Empty = 0,
  FlowingWater = 1,
  Water = 2,
  FlowingLava = 3,
  Lava = 4,
};

[[nodiscard]] constexpr FluidKind fluid_kind_flowing(FluidKind kind) {
  switch (kind) {
  case FluidKind::Water: return FluidKind::FlowingWater;
  case FluidKind::Lava: return FluidKind::FlowingLava;
  case FluidKind::Empty:
  case FluidKind::FlowingWater:
  case FluidKind::FlowingLava: return kind;
  }
  return FluidKind::Empty;
}

struct FluidState {
  FluidKind kind = FluidKind::Empty;
  std::uint8_t amount = 0;
  bool falling = false;

  friend constexpr bool operator==(const FluidState&, const FluidState&) = default;

  // Defined out of class: MSVC treats an in-class constexpr member of the
  // enclosing type as using an incomplete type.
  static const FluidState EMPTY;
  static const FluidState WATER;

  [[nodiscard]] constexpr bool is_empty() const { return kind == FluidKind::Empty; }
  [[nodiscard]] static FluidResult<FluidState, FluidDataError> from_block(const BlockState& state);
};

inline const FluidState FluidState::EMPTY{FluidKind::Empty, 0, false};
inline const FluidState FluidState::WATER{FluidKind::Water, 8, false};

[[nodiscard]] inline FluidResult<std::uint8_t, FluidDataError> fluid_parse_level(const std::string& raw) {
  std::size_t i = 0;
  if (!raw.empty() && raw[0] == '+') i = 1; // Rust u8 FromStr accepts a leading '+'.
  if (i == raw.size()) return FluidResult<std::uint8_t, FluidDataError>::err(fluid_data_error("invalid liquid block level"));
  unsigned value = 0;
  for (; i < raw.size(); ++i) {
    const char c = raw[i];
    if (c < '0' || c > '9') return FluidResult<std::uint8_t, FluidDataError>::err(fluid_data_error("invalid liquid block level"));
    value = value * 10u + static_cast<unsigned>(c - '0');
    if (value > 15u) return FluidResult<std::uint8_t, FluidDataError>::err(fluid_data_error("invalid liquid block level"));
  }
  return FluidResult<std::uint8_t, FluidDataError>::ok(static_cast<std::uint8_t>(value));
}

[[nodiscard]] inline bool fluid_is_water_plant(const std::string& name) {
  static constexpr const char* kNames[] = {"minecraft:kelp", "minecraft:kelp_plant", "minecraft:seagrass",
                                           "minecraft:tall_seagrass", "minecraft:bubble_column"};
  for (const char* candidate : kNames) {
    if (name == candidate) return true;
  }
  return false;
}

[[nodiscard]] inline bool fluid_is_falling_grate(const std::string& name) {
  static constexpr const char* kNames[] = {
      "minecraft:copper_grate", "minecraft:exposed_copper_grate", "minecraft:weathered_copper_grate",
      "minecraft:oxidized_copper_grate", "minecraft:waxed_copper_grate",
      "minecraft:waxed_exposed_copper_grate", "minecraft:waxed_weathered_copper_grate",
      "minecraft:waxed_oxidized_copper_grate"};
  for (const char* candidate : kNames) {
    if (name == candidate) return true;
  }
  return false;
}

inline FluidResult<FluidState, FluidDataError> FluidState::from_block(const BlockState& state) {
  const auto level_it = state.properties.find("level");
  const bool has_level = level_it != state.properties.end();
  FluidKind source = FluidKind::Empty;
  if (state.name == "minecraft:water") source = FluidKind::Water;
  else if (state.name == "minecraft:lava") source = FluidKind::Lava;
  // Rust also consults the mod fluid table for other names with `level`; without
  // a loaded content root that lookup returns None.
  if (source != FluidKind::Empty) {
    if (!has_level) return FluidResult<FluidState, FluidDataError>::err(fluid_data_error("invalid liquid block level"));
    auto level = fluid_parse_level(level_it->second);
    if (level.is_err()) return FluidResult<FluidState, FluidDataError>::err(level.error());
    const std::uint8_t amount = level.value();
    const FluidKind kind = amount == 0 ? source : fluid_kind_flowing(source);
    const std::uint8_t filled = (amount == 0 || amount >= 8) ? 8 : static_cast<std::uint8_t>(8 - amount);
    return FluidResult<FluidState, FluidDataError>::ok(FluidState{kind, filled, amount >= 8});
  }
  if (fluid_is_water_plant(state.name)) return FluidResult<FluidState, FluidDataError>::ok(WATER);
  const auto waterlogged = state.properties.find("waterlogged");
  if (waterlogged == state.properties.end() || waterlogged->second == "false") {
    return FluidResult<FluidState, FluidDataError>::ok(EMPTY);
  }
  if (waterlogged->second != "true") {
    return FluidResult<FluidState, FluidDataError>::err(fluid_data_error("invalid waterlogged block property"));
  }
  return FluidResult<FluidState, FluidDataError>::ok(
      FluidState{FluidKind::Water, 8, fluid_is_falling_grate(state.name)});
}

template <class R>
concept FluidBlockRegistry = requires(const R& registry, BlockStateId id) {
  { registry.size() } -> std::convertible_to<std::size_t>;
  { registry.state(id) } -> std::convertible_to<const BlockState&>;
};

// A registry-indexed presence table, built once from every registered state.
// Rust's FluidPresence::new is a static factory here because C++ constructors
// cannot return a Result.
template <class R>
class FluidPresence {
  static_assert(FluidBlockRegistry<R>, "FluidPresence requires a block registry");

 public:
  [[nodiscard]] static FluidResult<FluidPresence<R>, FluidDataError> create(const R& registry) {
    FluidPresence result;
    result.registry_ = std::addressof(registry);
    result.present_.reserve(registry.size());
    for (std::size_t i = 0; i < registry.size(); ++i) {
      try {
        const BlockState& state = registry.state(static_cast<BlockStateId>(i));
        auto fluid = FluidState::from_block(state);
        if (fluid.is_err()) return FluidResult<FluidPresence<R>, FluidDataError>::err(fluid.error());
        result.present_.push_back(!fluid.value().is_empty());
      } catch (const std::exception& error) {
        return FluidResult<FluidPresence<R>, FluidDataError>::err(fluid_data_error(error.what()));
      }
    }
    return FluidResult<FluidPresence<R>, FluidDataError>::ok(std::move(result));
  }

  [[nodiscard]] const R& registry() const { return *registry_; }
  [[nodiscard]] std::size_t size() const { return present_.size(); }
  [[nodiscard]] bool present(BlockStateId state) const { return present_[state]; } // precondition: state < size()

  [[nodiscard]] FluidResult<bool, FluidDataError> has_fluid(BlockStateId state) const {
    if (static_cast<std::size_t>(state) >= present_.size()) {
      return FluidResult<bool, FluidDataError>::err(fluid_data_error("fluid presence state outside registry"));
    }
    return FluidResult<bool, FluidDataError>::ok(present_[state]);
  }

 private:
  const R* registry_ = nullptr;
  std::vector<bool> present_;
};

template <class T>
[[nodiscard]] std::string fluid_error_display(const T& error) {
  if constexpr (requires { error.what(); }) return error.what();
  else if constexpr (requires { std::ostringstream{} << error; }) {
    std::ostringstream stream;
    stream << error;
    return stream.str();
  } else return std::string{};
}

// FluidOccupancyError<E>: World(E), Data(io::Error), NonFiniteBounds, BudgetExceeded.
template <class E>
struct FluidOccupancyError {
  enum class Kind : std::uint8_t { World, Data, NonFiniteBounds, BudgetExceeded };

  Kind kind = Kind::NonFiniteBounds;
  std::optional<E> world_error;
  std::optional<FluidDataError> data_error;

  [[nodiscard]] static FluidOccupancyError world(E error) {
    FluidOccupancyError result;
    result.kind = Kind::World;
    result.world_error.emplace(std::move(error));
    return result;
  }
  [[nodiscard]] static FluidOccupancyError data(FluidDataError error) {
    FluidOccupancyError result;
    result.kind = Kind::Data;
    result.data_error.emplace(std::move(error));
    return result;
  }
  [[nodiscard]] static FluidOccupancyError non_finite_bounds() {
    FluidOccupancyError result;
    result.kind = Kind::NonFiniteBounds;
    return result;
  }
  [[nodiscard]] static FluidOccupancyError budget_exceeded() {
    FluidOccupancyError result;
    result.kind = Kind::BudgetExceeded;
    return result;
  }
  [[nodiscard]] std::string message() const {
    switch (kind) {
    case Kind::World: return world_error ? fluid_error_display(*world_error) : std::string{"world error"};
    case Kind::Data: return data_error ? data_error->message : std::string{"data error"};
    case Kind::NonFiniteBounds: return "nonfinite fluid query bounds";
    case Kind::BudgetExceeded: return "fluid query budget exceeded";
    }
    return std::string{};
  }
};

struct FluidOccupancyAlwaysFalse {
  constexpr bool operator()(BlockStateId) const { return false; }
};

template <class S, class R>
concept FluidOccupancySection = requires(const S& section, std::size_t index) {
  { section.registry() } -> std::convertible_to<const R*>;
  { section.any_state(FluidOccupancyAlwaysFalse{}) } -> std::convertible_to<bool>;
  { section.get(index) } -> std::same_as<FluidResult<BlockStateId, FluidDataError>>;
};

// Associated Section is the C++ counterpart of Rust's concrete &BlockSection.
template <class W>
concept FluidOccupancyWorld = requires(W& world, typename W::Chunk chunk, std::int32_t x, std::int32_t y, std::int32_t z) {
  typename W::Error;
  typename W::Chunk;
  typename W::Section;
  { world.minimum_section_y() } -> std::same_as<FluidResult<std::int32_t, typename W::Error>>;
  { world.maximum_section_y() } -> std::same_as<FluidResult<std::int32_t, typename W::Error>>;
  { world.chunk(x, z) } -> std::same_as<FluidResult<typename W::Chunk, typename W::Error>>;
  { world.section(chunk, y) } -> std::same_as<FluidResult<const typename W::Section&, typename W::Error>>;
  { world.minimum_y() } -> std::same_as<FluidResult<std::int32_t, typename W::Error>>;
  { world.maximum_y() } -> std::same_as<FluidResult<std::int32_t, typename W::Error>>;
};

[[nodiscard]] constexpr std::int32_t fluid_floor_section(std::int32_t value) {
  const std::int64_t wide = value;
  return static_cast<std::int32_t>(wide >= 0 ? wide / 16 : -((-wide + 15) / 16));
}

[[nodiscard]] constexpr std::int32_t fluid_wrapping_shl4(std::int32_t value) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(value) << 4);
}

[[nodiscard]] constexpr std::int32_t fluid_wrapping_add15(std::int32_t value) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(value) + 15u);
}

// Rust's saturating float -> i32 cast after floor.
[[nodiscard]] inline std::int32_t fluid_floor_to_i32(double value) {
  const double floored = std::floor(value);
  if (floored >= static_cast<double>(std::numeric_limits<std::int32_t>::max()))
    return std::numeric_limits<std::int32_t>::max();
  if (floored <= static_cast<double>(std::numeric_limits<std::int32_t>::min()))
    return std::numeric_limits<std::int32_t>::min();
  return static_cast<std::int32_t>(floored);
}

// Inclusive floored AABB endpoints as in LevelReader.findBlocksIn. Budget counts
// chunk requests, section requests and inspected cells; exhaustion is an error,
// never an empty-world result. Dry palettes avoid cell scans.
template <class W, class R>
requires FluidOccupancyWorld<W> && FluidBlockRegistry<R> && FluidOccupancySection<typename W::Section, R>
[[nodiscard]] FluidResult<bool, FluidOccupancyError<typename W::Error>> contains_any_liquid(
    W& world, const FluidPresence<R>& presence, const facile::core::AABB& bounds, std::size_t budget) {
  using Error = typename W::Error;
  using Result = FluidResult<bool, FluidOccupancyError<Error>>;
  using SectionError = FluidOccupancyError<Error>;

  const auto a = bounds.min_position();
  const auto b = bounds.max_position();
  const std::array<double, 6> endpoints{a.x, a.y, a.z, b.x, b.y, b.z};
  for (double value : endpoints) {
    if (!std::isfinite(value)) return Result::err(SectionError::non_finite_bounds());
  }

  const facile::core::BlockPos pa{fluid_floor_to_i32(a.x), fluid_floor_to_i32(a.y), fluid_floor_to_i32(a.z)};
  const facile::core::BlockPos pb{fluid_floor_to_i32(b.x), fluid_floor_to_i32(b.y), fluid_floor_to_i32(b.z)};
  const facile::core::BlockPos low{std::min(pa.x, pb.x), std::min(pa.y, pb.y), std::min(pa.z, pb.z)};
  const facile::core::BlockPos high{std::max(pa.x, pb.x), std::max(pa.y, pb.y), std::max(pa.z, pb.z)};

  auto minimum_section = world.minimum_section_y();
  if (minimum_section.is_err()) return Result::err(SectionError::world(minimum_section.error()));
  auto maximum_section = world.maximum_section_y();
  if (maximum_section.is_err()) return Result::err(SectionError::world(maximum_section.error()));
  const std::int32_t min_y = std::max(minimum_section.value(), fluid_floor_section(low.y));
  const std::int32_t max_y = std::min(maximum_section.value(), fluid_floor_section(high.y));

  auto spend = [&budget]() -> std::optional<SectionError> {
    if (budget == 0) return SectionError::budget_exceeded();
    --budget;
    return std::nullopt;
  };
  const auto present = [&presence](BlockStateId id) {
    return static_cast<std::size_t>(id) < presence.size() && presence.present(id);
  };

  const std::int32_t first_x = fluid_floor_section(low.x);
  const std::int32_t last_x = fluid_floor_section(high.x);
  const std::int32_t first_z = fluid_floor_section(low.z);
  const std::int32_t last_z = fluid_floor_section(high.z);
  for (std::int32_t cx = first_x; cx <= last_x;) {
    for (std::int32_t cz = first_z; cz <= last_z;) {
      if (auto failure = spend()) return Result::err(*failure);
      auto chunk = world.chunk(cx, cz);
      if (chunk.is_err()) return Result::err(SectionError::world(chunk.error()));
      const auto handle = chunk.value();

      for (std::int32_t sy = min_y; sy <= max_y;) {
        if (auto failure = spend()) return Result::err(*failure);
        auto section_result = world.section(handle, sy);
        if (section_result.is_err()) return Result::err(SectionError::world(section_result.error()));
        const auto& section = section_result.value();
        if (section.registry() != std::addressof(presence.registry())) {
          return Result::err(SectionError::data(fluid_data_error("fluid query section registry mismatch")));
        }
        if (section.any_state(present)) {
          const facile::core::BlockPos origin{fluid_wrapping_shl4(cx), fluid_wrapping_shl4(sy),
                                              fluid_wrapping_shl4(cz)};
          const facile::core::BlockPos cell_min{std::max(origin.x, low.x) & 15,
                                                std::max(origin.y, low.y) & 15,
                                                std::max(origin.z, low.z) & 15};
          const facile::core::BlockPos cell_max{std::min(fluid_wrapping_add15(origin.x), high.x) & 15,
                                                std::min(fluid_wrapping_add15(origin.y), high.y) & 15,
                                                std::min(fluid_wrapping_add15(origin.z), high.z) & 15};
          for (std::int32_t iy = cell_min.y; iy <= cell_max.y;) {
            for (std::int32_t iz = cell_min.z; iz <= cell_max.z;) {
              for (std::int32_t ix = cell_min.x; ix <= cell_max.x;) {
                if (auto failure = spend()) return Result::err(*failure);
                const std::size_t index = static_cast<std::size_t>(iy * 256 + iz * 16 + ix);
                auto state = section.get(index);
                if (state.is_err()) return Result::err(SectionError::data(state.error()));
                auto water = presence.has_fluid(state.value());
                if (water.is_err()) return Result::err(SectionError::data(water.error()));
                if (water.value()) return Result::ok(true);
                if (ix == cell_max.x) break;
                ++ix;
              }
              if (iz == cell_max.z) break;
              ++iz;
            }
            if (iy == cell_max.y) break;
            ++iy;
          }
        }
        if (sy == max_y) break;
        ++sy;
      }
      if (cz == last_z) break;
      ++cz;
    }
    if (cx == last_x) break;
    ++cx;
  }

  // Native still evaluates both height guards after an empty scan.
  auto lowest = world.minimum_y();
  if (lowest.is_err()) return Result::err(SectionError::world(lowest.error()));
  auto highest = world.maximum_y();
  if (highest.is_err()) return Result::err(SectionError::world(highest.error()));
  return Result::ok(false);
}

} // namespace facile::world
