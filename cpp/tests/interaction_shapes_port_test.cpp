#include "facile/world/interaction_shapes.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace nbt = facile::core::nbt;
using facile::core::AABB;
using facile::core::BlockPos;
using facile::core::Direction;
using facile::core::Vec3;
using facile::world::BlockRegistryView;
using facile::world::BlockStateId;
using facile::world::InteractionShapes;

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

std::int64_t double_bits(double value) { return static_cast<std::int64_t>(std::bit_cast<std::uint64_t>(value)); }

nbt::Tag state_tag(const char* name) { return facile::world::BlockState{name, {}}.to_nbt(); }

// Canonical 1 is the empty shape; canonical 2 is the full block.
nbt::Tag shape_entry(bool empty, bool canonical) {
  nbt::Compound fields;
  if (canonical) fields["canonical"] = nbt::Tag::byte(empty ? 1 : 2);
  const std::vector<std::int64_t> coords = empty ? std::vector<std::int64_t>{0}
                                                 : std::vector<std::int64_t>{double_bits(0.0), double_bits(1.0)};
  fields["x"] = nbt::Tag{coords};
  fields["y"] = nbt::Tag{coords};
  fields["z"] = nbt::Tag{coords};
  fields["occupied"] = empty ? nbt::Tag{std::vector<std::uint8_t>{}} : nbt::Tag{std::vector<std::uint8_t>{1}};
  fields["cube_axes"] = nbt::Tag::byte(empty ? 0 : 7);
  fields["discrete_min"] = nbt::Tag{std::vector<std::int32_t>{0, 0, 0}};
  fields["discrete_max"] =
      empty ? nbt::Tag{std::vector<std::int32_t>{0, 0, 0}} : nbt::Tag{std::vector<std::int32_t>{1, 1, 1}};
  fields["cube"] = nbt::Tag::byte(empty ? 0 : 1);
  return nbt::Tag::compound(std::move(fields));
}

nbt::Tag table(bool canonical, std::vector<std::int32_t> cached) {
  nbt::Compound root;
  root["kind"] = nbt::Tag::string("interaction");
  root["DataVersion"] = nbt::Tag::int_(facile::world::kInteractionDataVersion);
  root["states"] = nbt::Tag::list({state_tag("minecraft:air"), state_tag("minecraft:stone")});
  root["shapes"] = nbt::Tag::list({shape_entry(true, canonical), shape_entry(false, canonical)});
  root["cached_shapes"] = nbt::Tag{std::move(cached)};
  root["context_shapes"] = nbt::Tag::list({nbt::Tag::compound(
      {{"state", nbt::Tag::int_(1)}, {"interaction", nbt::Tag::int_(1)}})});
  return nbt::Tag::compound(std::move(root));
}

bool rejects(const nbt::Tag& tag, const BlockRegistryView& registry) {
  try {
    const InteractionShapes parsed = InteractionShapes::from_nbt(tag, registry);
    (void)parsed.registry().len();
  } catch (const std::runtime_error&) {
    return true;
  }
  return false;
}

} // namespace

int main() {
  const BlockRegistryView registry({{"minecraft:air", {}}, {"minecraft:stone", {}}});

  // Ray from (-1, .5, -1) to (3, .5, 2): the outline block is entered on the
  // z-min face at t=1/3, location (1/3, .5, 0). An earlier x-min interaction
  // face at t=1/8 replaces only the direction (West), never the point.
  const Vec3 start{-1.0, 0.5, -1.0};
  const Vec3 end{3.0, 0.5, 2.0};
  const BlockPos block{0, 0, 0};
  const std::vector<AABB> outline{AABB{0.0, 0.0, 0.0, 1.0, 1.0, 1.0}};
  const std::vector<AABB> interaction_early{AABB{-0.5, 0.0, -1.0, 1.0, 1.0, 1.0}};
  const std::vector<AABB> interaction_late{AABB{0.5, 0.0, -1.0, 1.0, 1.0, 1.0}};

  const auto early = facile::world::clip_with_interaction_override(outline, interaction_early, start, end, block);
  if (!early) {
    std::cerr << "outline hit missing\n";
    return 1;
  }
  if (early->direction != Direction::West || !near(early->location.x, 1.0 / 3.0) || !near(early->location.y, 0.5) ||
      !near(early->location.z, 0.0) || early->inside) {
    std::cerr << "earlier interaction must change only the face\n";
    return 1;
  }

  const auto late = facile::world::clip_with_interaction_override(outline, interaction_late, start, end, block);
  if (!late || late->direction != Direction::North || !near(late->location.x, 1.0 / 3.0)) {
    std::cerr << "later interaction must not change the face\n";
    return 1;
  }

  const std::vector<AABB> far{AABB{5.0, 0.0, 0.0, 6.0, 1.0, 1.0}};
  if (facile::world::clip_with_interaction_override(far, outline, start, end, block)) {
    std::cerr << "interaction cannot create a hit when the outline misses\n";
    return 1;
  }

  const InteractionShapes shapes = InteractionShapes::from_nbt(table(true, {0, 1}), registry);
  if (shapes.registry().len() != 2 || shapes.registry().state(BlockStateId{1}) == nullptr ||
      shapes.registry().state(BlockStateId{1})->name != "minecraft:stone") {
    std::cerr << "registry view\n";
    return 1;
  }
  if (!shapes.shape(BlockStateId{0}).is_empty() || !shapes.shape(BlockStateId{1}).is_block()) {
    std::cerr << "canonical shape identities\n";
    return 1;
  }

  nbt::Tag wrong_kind = table(true, {0, 1});
  wrong_kind.as_compound()->at("kind") = nbt::Tag::string("collision");
  if (!rejects(wrong_kind, registry)) {
    std::cerr << "wrong kind accepted\n";
    return 1;
  }
  if (!rejects(table(false, {0, 1}), registry)) {
    std::cerr << "missing canonical identities accepted\n";
    return 1;
  }
  if (!rejects(table(true, {0, -1}), registry)) {
    std::cerr << "unbound state accepted\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
