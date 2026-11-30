#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string_view>
#include <stdexcept>
#include <string>

#include "facile/core/nbt.hpp"
#include "facile/core/position.hpp"
#include "facile/core/ticks.hpp"
#include "facile/world/block_state.hpp"
#include "facile/world/saved_paletted.hpp"
#include "facile/world/tick_data.hpp"

namespace facile::world {

inline constexpr std::int32_t kMinecraftDataVersion = 2630; // TODO: pin actual 26.3 DATA_VERSION when porting registry/save.

// Saved chunk root + position, ported subset from horizon-world chunk.rs ChunkData.
class ChunkData {
public:
  explicit ChunkData(facile::core::nbt::NamedTag root) {
    using namespace facile::core::nbt;
    position_ = facile::core::ChunkPos{int_or_zero(root.tag, "xPos"), int_or_zero(root.tag, "zPos")};
    const Tag* ver = root.tag.get("DataVersion");
    if (!ver || ver->type() != Type::Int) throw std::invalid_argument("chunk is missing DataVersion");
    // data fixing not implemented in bootstrap; require pinned version if provided.
    // (TODO: kMinecraftDataVersion exact pin + datafix.)
    // Ensure sections list exists.
    auto* map = root.tag.as_compound();
    if (!map) throw std::invalid_argument("chunk root is not compound");
    if (const Tag* s = root.tag.get("sections"); !s || s->type() != Type::List) {
      (*map)["sections"] = Tag::list(List{});
    }
    // validate sections Y uniqueness.
    std::set<std::int8_t> seen;
    if (const Tag* s = root.tag.get("sections")) {
      for (const Tag& section : *s->as_list()) {
        const Tag* y = section.get("Y");
        if (!y || y->type() != Type::Byte) throw std::invalid_argument("section is missing byte Y");
        auto yv = std::get<std::int8_t>(y->value);
        if (!seen.insert(yv).second) throw std::invalid_argument("duplicate section Y");
      }
    }
    root_ = std::move(root);
  }

  [[nodiscard]] facile::core::ChunkPos position() const { return position_; }
  [[nodiscard]] const facile::core::nbt::NamedTag& root() const { return root_; }
  [[nodiscard]] facile::core::nbt::NamedTag& root() { return root_; }
  [[nodiscard]] facile::core::nbt::NamedTag into_nbt() { return std::move(root_); }

  // legacy_entities: saved `entities` list (pre-1.17 chunks), else empty.
  [[nodiscard]] facile::core::nbt::List legacy_entities() const {
    if (const Tag* e = root_.tag.get("entities")) if (auto* l = e->as_list()) return *l;
    return {};
  }

  // saved_ticks: chunk-retained scheduled ticks (Rust ChunkData::saved_ticks).
  [[nodiscard]] facile::core::ChunkTicks saved_ticks(
      TickKind kind, const std::function<std::optional<facile::core::TickTypeId>(const std::string&)>& resolve) const {
    const facile::core::nbt::Tag* tag = root_.tag.get(std::string(tick_kind_field(kind)));
    if (!tag) return facile::core::ChunkTicks{};
    auto ticks = read_tick_list(*tag, resolve);
    std::vector<facile::core::SavedTick> retained;
    for (const auto& t : ticks) if (t.pos.chunk() == position_) retained.push_back(t);
    return facile::core::ChunkTicks::from_saved(std::move(retained));
  }

  // set_saved_ticks (Rust ChunkData::set_saved_ticks).
  void set_saved_ticks(TickKind kind, const std::vector<facile::core::SavedTick>& ticks,
                       const std::function<std::optional<std::string>(facile::core::TickTypeId)>& name) {
    for (const auto& t : ticks) if (t.pos.chunk() != position_) throw std::invalid_argument("saved tick is outside this chunk");
    auto* map = root_.tag.as_compound();
    if (!map) throw std::invalid_argument("chunk root is not compound");
    (*map)[std::string(tick_kind_field(kind))] = write_tick_list(ticks, name);
  }

  [[nodiscard]] std::optional<BlockState> block(const facile::core::BlockPos& bp) const {
    auto idx = section_index(bp);
    if (!idx) return std::nullopt;
    const Tag* sections = root_.tag.get("sections");
    const auto& list = *sections->as_list();
    const Tag* container = list[*idx].get("block_states");
    if (!container) return std::nullopt;
    auto palette = SavedPalettedContainer::from_nbt(*container, 4096, 4);
    return BlockState::from_nbt(palette.get(section_index_of(bp)));
  }

  // Storage-only mutation.
  BlockState set_block_data(const facile::core::BlockPos& bp, BlockState state) {
    auto idx = section_index(bp);
    if (!idx) throw std::invalid_argument("section is not present");
    Tag* sections = root_.tag.get("sections");
    auto& list = *sections->as_list();
    Tag* container = list[*idx].get("block_states");
    if (!container) throw std::invalid_argument("section has no block-state data");
    auto palette = SavedPalettedContainer::from_nbt(*container, 4096, 4);
    BlockState old = BlockState::from_nbt(palette.get(section_index_of(bp)));
    palette.set(section_index_of(bp), state.to_nbt());
    *container = palette.to_nbt();
    return old;
  }

private:
  [[nodiscard]] std::optional<std::size_t> section_index(const facile::core::BlockPos& bp) const {
    if (bp.chunk() != position_) throw std::invalid_argument("block is outside this chunk");
    const std::int32_t sy = bp.y >> 4;
    const Tag* sections = root_.tag.get("sections");
    const auto& list = *sections->as_list();
    for (std::size_t i = 0; i < list.size(); ++i) {
      const Tag* y = list[i].get("Y");
      if (y && y->type() == facile::core::nbt::Type::Byte && std::get<std::int8_t>(y->value) == sy) return i;
    }
    return std::nullopt;
  }

  [[nodiscard]] static std::size_t section_index_of(const facile::core::BlockPos& bp) {
    return static_cast<std::size_t>(((bp.y & 15) << 8) | ((bp.z & 15) << 4) | (bp.x & 15));
  }

  [[nodiscard]] static std::int32_t int_or_zero(const facile::core::nbt::Tag& tag, const std::string& key) {
    const Tag* v = tag.get(key);
    if (!v) return 0;
    if (auto* i = std::get_if<std::int32_t>(&v->value)) return *i;
    if (auto* i = std::get_if<std::int16_t>(&v->value)) return *i;
    if (auto* i = std::get_if<std::int8_t>(&v->value)) return *i;
    if (auto* i = std::get_if<std::int64_t>(&v->value)) return static_cast<std::int32_t>(*i);
    return 0;
  }

  facile::core::nbt::NamedTag root_;
  facile::core::ChunkPos position_{};
};

} // namespace facile::world
