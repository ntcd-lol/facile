#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

#include "facile/core/position.hpp"
#include "facile/core/shape.hpp"
#include "facile/core/vec3.hpp"

namespace facile::world {

// Only the pinned vanilla fluid pieces the shape cache needs. Scoped here so a
// later, fuller fluid port can define its own kinds/states alongside this one.
namespace fluid_shape {

enum class FluidKind : std::uint8_t {
  Empty = 0,
  FlowingWater = 1,
  Water = 2,
  FlowingLava = 3,
  Lava = 4,
};

[[nodiscard]] constexpr std::size_t fluid_index(FluidKind kind) noexcept {
  return static_cast<std::size_t>(kind);
}

[[nodiscard]] constexpr FluidKind fluid_source(FluidKind kind) noexcept {
  switch (kind) {
  case FluidKind::FlowingWater: return FluidKind::Water;
  case FluidKind::FlowingLava: return FluidKind::Lava;
  default: return kind; // Empty, Water and Lava are their own sources.
  }
}

[[nodiscard]] constexpr bool same_family(FluidKind first, FluidKind second) noexcept {
  return fluid_source(first) == fluid_source(second);
}

// std::expected is C++23; this carries Rust's Result<T, W::Error> shape in C++20.
template <class T, class E>
class Result {
 public:
  static Result ok(T value) { return Result(std::in_place_index<0>, std::move(value)); }
  static Result err(E error) { return Result(std::in_place_index<1>, std::move(error)); }

  [[nodiscard]] bool is_ok() const noexcept { return value_.index() == 0; }
  [[nodiscard]] bool is_err() const noexcept { return value_.index() == 1; }

  [[nodiscard]] T& value() & { return std::get<0>(value_); }
  [[nodiscard]] const T& value() const& { return std::get<0>(value_); }
  [[nodiscard]] T&& value() && { return std::get<0>(std::move(value_)); }
  [[nodiscard]] E& error() & { return std::get<1>(value_); }
  [[nodiscard]] const E& error() const& { return std::get<1>(value_); }
  [[nodiscard]] E&& error() && { return std::get<1>(std::move(value_)); }

 private:
  template <std::size_t I, class V>
  Result(std::in_place_index_t<I> tag, V&& v) : value_(tag, std::forward<V>(v)) {}

  std::variant<T, E> value_;
};

class FluidState {
 public:
  static constexpr FluidState empty() noexcept { return FluidState(FluidKind::Empty, 0, false); }
  static constexpr FluidState water() noexcept { return FluidState(FluidKind::Water, 8, false); }

  // FluidState::new: the empty fluid ignores amount and falling.
  static constexpr FluidState make(FluidKind kind, std::uint8_t amount, bool falling) noexcept {
    return kind == FluidKind::Empty ? empty() : FluidState(kind, amount, falling);
  }

  [[nodiscard]] constexpr FluidKind kind() const noexcept { return kind_; }
  [[nodiscard]] constexpr std::uint8_t amount() const noexcept { return amount_; }
  [[nodiscard]] constexpr bool falling() const noexcept { return falling_; }
  [[nodiscard]] constexpr float own_height() const noexcept {
    return static_cast<float>(amount_) / 9.0f;
  }

  template <class World>
  [[nodiscard]] Result<float, typename World::Error> height_at(World& world,
                                                              const facile::core::BlockPos& position) const {
    using Error = typename World::Error;
    if (kind_ == FluidKind::Empty) return Result<float, Error>::ok(0.0f);
    // Vanilla uses wrapping_add(1) on the Y component.
    const auto above = facile::core::BlockPos{
        position.x, std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(position.y) + 1u), position.z};
    auto fluid = world.fluid(above);
    if (fluid.is_err()) return Result<float, Error>::err(std::move(fluid).error());
    return Result<float, Error>::ok(same_family(kind_, fluid.value().kind()) ? 1.0f : own_height());
  }

 private:
  constexpr FluidState(FluidKind kind, std::uint8_t amount, bool falling) noexcept
      : kind_(kind), amount_(amount), falling_(falling) {}

  FluidKind kind_ = FluidKind::Empty;
  std::uint8_t amount_ = 0;
  bool falling_ = false;
};

template <class W>
concept FluidHeightWorld = requires(W& world, const facile::core::BlockPos& position) {
  typename W::Error;
  { world.fluid(position) } -> std::same_as<Result<FluidState, typename W::Error>>;
};

} // namespace fluid_shape

/// Persistent pinned-fluid collision shapes with first-query caching.
/// Share this cache across world views using the same fluid registry.
class FluidShapeCache {
 public:
  static constexpr std::size_t kKindCount = 5;
  static constexpr std::size_t kFallingCount = 2;
  static constexpr std::size_t kAmountCount = 9;
  static constexpr std::size_t kSlotCount = kKindCount * kFallingCount * kAmountCount; // 5 * 18

  FluidShapeCache() = default;

  [[nodiscard]] std::size_t cached_states() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(shapes_.begin(), shapes_.end(), [](const auto& shape) { return shape.has_value(); }));
  }

  template <class W>
    requires fluid_shape::FluidHeightWorld<W>
  [[nodiscard]] fluid_shape::Result<facile::core::VoxelShape, typename W::Error> shape(
      W& world, const fluid_shape::FluidState& state, const facile::core::BlockPos& position) {
    using Result = fluid_shape::Result<facile::core::VoxelShape, typename W::Error>;
    const auto kind = state.kind();
    if (kind == fluid_shape::FluidKind::Empty) return Result::ok(facile::core::VoxelShape::empty());

    // The pinned registry has kinds 0..4 and amounts 0..8; Rust would panic here.
    if (fluid_shape::fluid_index(kind) >= kKindCount ||
        static_cast<std::size_t>(state.amount()) >= kAmountCount) {
      throw std::out_of_range("fluid state outside the pinned table");
    }
    // kind.index() * 18 + falling * 9 + amount; amount nine is never present.
    const std::size_t index = fluid_shape::fluid_index(kind) * (kFallingCount * kAmountCount) +
                              (state.falling() ? kAmountCount : 0u) + static_cast<std::size_t>(state.amount());
    if (shapes_[index]) return Result::ok(*shapes_[index]);

    auto height = state.height_at(world, position);
    if (height.is_err()) return Result::err(std::move(height).error());
    // Aabb::new(Vec3::ZERO, Vec3::new(1.0, height, 1.0)).
    const double h = static_cast<double>(height.value());
    auto built = facile::core::VoxelShape::from_box(
        facile::core::AABB{0.0, 0.0, 0.0, 1.0, h, 1.0});
    if (!built.is_ok()) throw std::logic_error("validated pinned fluid height"); // Rust expect().
    facile::core::VoxelShape value = std::move(*built.value);
    shapes_[index] = value;
    return Result::ok(std::move(value));
  }

 private:
  std::array<std::optional<facile::core::VoxelShape>, kSlotCount> shapes_{};
};

} // namespace facile::world
