#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "facile/core/nbt.hpp"
#include "facile/core/packed_storage.hpp"

namespace facile::world {

using facile::core::nbt::Compound;
using facile::core::nbt::Tag;

// Saved-section paletted container (NBT palette + packed data), ported from horizon-world chunk.rs PalettedContainer.
class SavedPalettedContainer {
public:
  static SavedPalettedContainer uniform(Tag value, std::size_t entries, std::uint8_t min_bits) {
    if (entries == 0 || min_bits < 1 || min_bits > 32) throw std::invalid_argument("invalid palette dimensions");
    if (value.type() == facile::core::nbt::Type::End) throw std::invalid_argument("End cannot be a palette entry");
    SavedPalettedContainer c;
    c.palette_.push_back(std::move(value));
    c.entries_ = entries;
    c.min_bits_ = min_bits;
    return c;
  }

  static SavedPalettedContainer from_nbt(const Tag& tag, std::size_t entries, std::uint8_t min_bits) {
    auto* map = tag.as_compound();
    if (!map) throw std::invalid_argument("palette container is not a compound");
    auto* palette_list = tag.get("palette") ? tag.get("palette")->as_list() : nullptr;
    if (!palette_list || palette_list->empty()) throw std::invalid_argument("missing/empty palette list");
    SavedPalettedContainer result = uniform((*palette_list)[0], entries, min_bits);
    for (const Tag& t : *palette_list) if (t.type() == facile::core::nbt::Type::End) throw std::invalid_argument("invalid palette");
    result.palette_ = *palette_list;
    const std::uint8_t bits = bits_for_palette(result.palette_.size(), min_bits);
    if (bits > 0) {
      const Tag* data = tag.get("data");
      auto* words = data ? std::get_if<std::vector<std::int64_t>>(&data->value) : nullptr;
      if (!words) throw std::invalid_argument("nonuniform palette is missing data");
      std::vector<std::uint64_t> w; w.reserve(words->size());
      for (std::int64_t v : *words) w.push_back(static_cast<std::uint64_t>(v));
      auto storage = facile::core::PackedStorage::from_words(bits, entries, std::move(w));
      for (std::size_t i = 0; i < entries; ++i) if (storage.get(i) >= result.palette_.size()) throw std::invalid_argument("palette index outside palette");
      result.storage_ = std::move(storage);
    }
    result.extra_ = *map;
    result.extra_.erase("palette");
    result.extra_.erase("data");
    return result;
  }

  [[nodiscard]] std::uint8_t bits() const { return storage_ ? storage_->bits() : 0; }
  [[nodiscard]] std::size_t palette_len() const { return palette_.size(); }
  [[nodiscard]] const std::vector<Tag>& palette() const { return palette_; }

  // All values in index order.
  void unpack(std::vector<Tag>& out) const {
    out.clear(); out.reserve(entries_);
    for (std::size_t i = 0; i < entries_; ++i) out.push_back(get(i));
  }

  [[nodiscard]] const Tag& get(std::size_t index) const {
    if (index >= entries_) throw std::out_of_range("section index out of bounds");
    const std::uint32_t pi = storage_ ? storage_->get(index) : 0;
    return palette_[pi];
  }

  Tag set(std::size_t index, Tag value) {
    Tag old = get(index);
    if (value.type() == facile::core::nbt::Type::End) throw std::invalid_argument("End cannot be a palette entry");
    std::size_t id;
    bool found = false;
    for (std::size_t i = 0; i < palette_.size(); ++i) if (palette_[i] == value) { id = i; found = true; break; }
    if (!found) {
      id = palette_.size();
      const std::uint8_t next_bits = bits_for_palette(palette_.size() + 1, min_bits_);
      if (next_bits != bits()) {
        auto next = facile::core::PackedStorage::create(next_bits, entries_);
        if (storage_) for (std::size_t i = 0; i < entries_; ++i) next.set(i, storage_->get(i));
        storage_ = std::move(next);
      }
      palette_.push_back(std::move(value));
    }
    if (storage_) storage_->set(index, static_cast<std::uint32_t>(id));
    return old;
  }

  // Rebuild a minimal palette in first-use order, preserving every entry.
  void compact() {
    std::vector<Tag> values; values.reserve(entries_);
    for (std::size_t i = 0; i < entries_; ++i) values.push_back(get(i));
    Compound extra = std::move(extra_);
    *this = uniform(values[0], entries_, min_bits_);
    for (std::size_t i = 0; i < values.size(); ++i) set(i, values[i]);
    extra_ = std::move(extra);
  }

  Tag to_nbt() const {
    Compound map = extra_;
    // re-pack first-use order palette.
    std::vector<Tag> palette;
    std::vector<std::uint32_t> ids; ids.reserve(entries_);
    for (std::size_t i = 0; i < entries_; ++i) {
      const Tag& v = get(i);
      std::uint32_t id = 0; bool found=false;
      for (std::size_t k = 0; k < palette.size(); ++k) if (palette[k] == v) { id = static_cast<std::uint32_t>(k); found=true; break; }
      if (!found) { id = static_cast<std::uint32_t>(palette.size()); palette.push_back(v); }
      ids.push_back(id);
    }
    const std::uint8_t bits = bits_for_palette(palette.size(), min_bits_);
    auto list = std::make_shared<facile::core::nbt::List>(palette);
    map["palette"] = Tag{list};
    if (bits > 0) {
      auto st = facile::core::PackedStorage::create(bits, entries_);
      for (std::size_t i = 0; i < entries_; ++i) st.set(i, ids[i]);
      std::vector<std::int64_t> words; words.reserve(st.words().size());
      for (std::uint64_t w : st.words()) words.push_back(static_cast<std::int64_t>(w));
      map["data"] = Tag{std::move(words)};
    }
    return Tag::compound(std::move(map));
  }

  static std::uint8_t bits_for_palette(std::size_t len, std::uint8_t min_bits) {
    if (len <= 1) return 0;
    // ceil log2
    std::uint8_t bits = 0; std::size_t n = len - 1; while (n) { ++bits; n >>= 1; }
    return std::max(bits, min_bits);
  }

private:
  std::vector<Tag> palette_;
  std::optional<facile::core::PackedStorage> storage_;
  std::size_t entries_ = 0;
  std::uint8_t min_bits_ = 1;
  Compound extra_;
};

} // namespace facile::world
