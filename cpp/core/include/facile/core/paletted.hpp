#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

#include "facile/core/packed_storage.hpp"

namespace facile::core {

// Resident PalettedContainer ported from Horizon's horizon-core paletted.rs.
enum class PalettedKind { Blocks, Biomes };

enum class PaletteConfigKind { Single, List, Global };

struct PaletteConfig {
  PaletteConfigKind kind = PaletteConfigKind::Single;
  std::uint8_t bits = 0; // for List
  friend constexpr bool operator==(const PaletteConfig&, const PaletteConfig&) = default;
};

struct PalettedStrategy {
  PalettedKind kind;
  std::uint8_t global_bits;

  static constexpr PalettedStrategy blocks(std::uint8_t global_bits) { return {PalettedKind::Blocks, global_bits}; }
  static constexpr PalettedStrategy biomes(std::uint8_t global_bits) { return {PalettedKind::Biomes, global_bits}; }

  [[nodiscard]] constexpr std::size_t entries() const { return kind == PalettedKind::Blocks ? 4096 : 64; }

  [[nodiscard]] constexpr PaletteConfig config(std::uint8_t bits) const {
    if (bits == 0) return {PaletteConfigKind::Single, 0};
    if (kind == PalettedKind::Blocks) {
      if (bits <= 4) return {PaletteConfigKind::List, 4};
      if (bits <= 8) return {PaletteConfigKind::List, bits};
      return {PaletteConfigKind::Global, 0};
    }
    // Biomes
    if (bits <= 3) return {PaletteConfigKind::List, bits};
    return {PaletteConfigKind::Global, 0};
  }

  [[nodiscard]] constexpr std::uint8_t storage_bits(PaletteConfig config) const {
    switch (config.kind) {
    case PaletteConfigKind::Single: return 0;
    case PaletteConfigKind::List: return config.bits;
    case PaletteConfigKind::Global: return global_bits;
    }
    return 0;
  }

  [[nodiscard]] constexpr bool wire_has_palette(std::uint8_t bits) const { return config(bits).kind != PaletteConfigKind::Global; }
};

struct WirePalette {
  std::uint8_t bits = 0;
  std::vector<std::uint32_t> palette;
  std::vector<std::uint64_t> words;
};

struct Packed {
  std::vector<std::uint32_t> palette;
  std::uint8_t bits = 0;
  std::optional<std::vector<std::uint64_t>> data;
};
using PalettedPacked = Packed;

class PalettedContainer {
public:
  PalettedContainer(PalettedStrategy strategy, std::uint32_t value) : strategy_(strategy), bits_(0) { palette_ = Single{value}; }

  [[nodiscard]] PalettedStrategy strategy() const { return strategy_; }
  [[nodiscard]] std::uint8_t bits() const { return bits_; }
  [[nodiscard]] bool is_global() const { return std::holds_alternative<Global>(palette_); }

  [[nodiscard]] std::size_t palette_len() const {
    if (std::holds_alternative<Single>(palette_)) return 1;
    if (auto* l = std::get_if<List>(&palette_)) return l->values.size();
    return std::size_t(1) << std::min<std::uint8_t>(bits_, 31);
  }

  [[nodiscard]] const std::vector<std::uint32_t>* palette() const {
    if (auto* l = std::get_if<List>(&palette_)) return &l->values;
    return nullptr;
  }

  [[nodiscard]] std::uint32_t get(std::size_t i) const {
    if (auto* s = std::get_if<Single>(&palette_)) return s->value;
    const std::uint32_t raw = read_word(words_, bits_, i);
    if (auto* l = std::get_if<List>(&palette_)) return l->values[raw];
    return raw; // Global
  }

  // getAndSet
  std::uint32_t set(std::size_t i, std::uint32_t value) {
    const std::uint32_t id = id_for(value);
    if (auto* s = std::get_if<Single>(&palette_)) return s->value;
    const std::uint32_t old = read_word(words_, bits_, i);
    write_word(words_, bits_, i, id);
    if (auto* l = std::get_if<List>(&palette_)) return l->values[old];
    return old; // Global
  }

  // get_run: entries start..start+out.size, palette matched once.
  void get_run(std::size_t start, std::vector<std::uint32_t>& out) const {
    if (auto* s = std::get_if<Single>(&palette_)) { std::fill(out.begin(), out.end(), s->value); return; }
    for (std::size_t k = 0; k < out.size(); ++k) out[k] = get(start + k);
  }

  // Whether stored the same way (bits, palette, words).
  [[nodiscard]] bool same_storage(const PalettedContainer& other) const {
    return bits_ == other.bits_ && palette_ == other.palette_ && words_ == other.words_;
  }

  // Whether every entry equals `value`.
  [[nodiscard]] bool is_uniform(std::uint32_t value) const {
    const std::size_t n = strategy_.entries();
    if (n == 0) return true;
    for (std::size_t i = 0; i < n; ++i) if (get(i) != value) return false;
    return true;
  }

  // Whether all entries are equal (returns the value via out).
  [[nodiscard]] std::optional<std::uint32_t> uniform() const {
    const std::size_t n = strategy_.entries();
    if (n == 0) return std::nullopt;
    const std::uint32_t first = get(0);
    for (std::size_t i = 1; i < n; ++i) if (get(i) != first) return std::nullopt;
    return first;
  }

  // unpack_ids_mapped: out[i]=map[id]; single leaves out unchanged.
  template <class T>
  void unpack_ids_mapped(std::vector<T>& out, const std::vector<T>& map) const {
    out.assign(strategy_.entries(), T{});
    if (bits_ == 0) return; // single value stores no ids
    const std::size_t bits = bits_, per = 64 / bits; const std::uint64_t m = mask(bits);
    std::size_t idx = 0;
    for (std::uint64_t word : words_) {
      for (std::size_t slot = 0; slot < per && idx < out.size(); ++slot, ++idx) out[idx] = map[(word >> (slot * bits)) & m];
    }
  }

  // unpack_ids: list-palette ids + list, nullopt for single/global.
  std::optional<const std::vector<std::uint32_t>*> unpack_ids(std::vector<std::uint16_t>& ids) const {
    auto* l = std::get_if<List>(&palette_);
    if (!l) return std::nullopt;
    ids.assign(strategy_.entries(), 0);
    const std::size_t bits = bits_, per = bits==0?ids.size():64/bits; const std::uint64_t m = mask(bits);
    std::size_t idx = 0;
    for (std::uint64_t word : words_) for (std::size_t slot=0; slot<per && idx<ids.size(); ++slot, ++idx) ids[idx] = static_cast<std::uint16_t>((word >> (slot*bits)) & m);
    return &l->values;
  }

  // PalettedContainer.read: `bits`, palette VarInt entries (single one for bits==0, none for global), longs.
  static PalettedContainer from_wire(PalettedStrategy strategy, std::uint8_t bits,
                                     std::vector<std::uint32_t> palette, std::vector<std::uint64_t> words) {
    const PaletteConfig cfg = strategy.config(bits);
    const std::uint8_t storage_bits = strategy.storage_bits(cfg);
    const std::size_t entries = strategy.entries();
    const std::size_t expected = storage_len(storage_bits, entries);
    if (words.size() != expected) throw std::invalid_argument("PalettedContainer::from_wire bad storage");
    PalettedContainer result(strategy, 0);
    switch (cfg.kind) {
    case PaletteConfigKind::Single:
      if (palette.size() != 1) throw std::invalid_argument("PalettedContainer::from_wire bad palette");
      result.palette_ = Single{palette[0]};
      result.bits_ = 0;
      return result;
    case PaletteConfigKind::List:
      if (palette.empty() || palette.size() > (std::size_t(1) << cfg.bits))
        throw std::invalid_argument("PalettedContainer::from_wire bad palette");
      result.palette_ = List{std::move(palette)};
      result.bits_ = cfg.bits;
      result.words_ = std::move(words);
      result.check_indices();
      return result;
    case PaletteConfigKind::Global:
      result.palette_ = Global{};
      result.bits_ = storage_bits;
      result.words_ = std::move(words);
      return result;
    }
    throw std::invalid_argument("PalettedContainer::from_wire unknown config");
  }

  // PalettedContainer::from_packed: from saved form (palette + optional data).
  static PalettedContainer from_packed(PalettedStrategy strategy, std::vector<std::uint32_t> palette,
                                       const std::optional<std::vector<std::uint64_t>>& data) {
    if (palette.empty()) throw std::invalid_argument("PalettedContainer::from_packed empty palette");
    const PaletteConfig cfg = strategy.config(ceil_log2(palette.size()));
    const std::size_t entries = strategy.entries();
    std::uint8_t disc_bits = 0;
    switch (cfg.kind) {
    case PaletteConfigKind::Single:
      return PalettedContainer(strategy, palette[0]);
    case PaletteConfigKind::List: disc_bits = cfg.bits; break;
    case PaletteConfigKind::Global: disc_bits = ceil_log2(palette.size()); break;
    }
    if (!data) throw std::invalid_argument("PalettedContainer::from_packed missing data");
    const std::size_t expected = storage_len(disc_bits, entries);
    if (data->size() != expected) throw std::invalid_argument("PalettedContainer::from_packed bad storage");
    if (cfg.kind == PaletteConfigKind::List) {
      PalettedContainer result(strategy, 0);
      result.palette_ = List{std::move(palette)};
      result.bits_ = disc_bits;
      result.words_ = *data;
      result.check_indices();
      return result;
    }
    std::vector<std::uint32_t> ids;
    ids.reserve(entries);
    for (std::size_t i = 0; i < entries; ++i) {
      const std::uint32_t index = read_word(*data, disc_bits, i);
      if (index >= palette.size()) throw std::invalid_argument("PalettedContainer::from_packed bad index");
      ids.push_back(index);
    }
    return build(strategy, std::move(palette), ids);
  }

  // PalettedContainer::from_values: smallest configuration for distinct count, first-occurrence ids.
  static PalettedContainer from_values(PalettedStrategy strategy, const std::vector<std::uint32_t>& values) {
    const std::size_t entries = strategy.entries();
    if (values.size() != entries) throw std::invalid_argument("PalettedContainer::from_values bad length");
    auto [palette, ids] = palette_ids(values);
    return build(strategy, std::move(palette), ids);
  }

  // has: whether any ENTRY satisfies predicate (unused palette entries don't count).
  template <class Pred>
  [[nodiscard]] bool has(Pred predicate) const {
    if (auto* s = std::get_if<Single>(&palette_)) return predicate(s->value);
    if (auto* l = std::get_if<List>(&palette_)) {
      const std::size_t n = strategy_.entries();
      for (std::size_t i = 0; i < n; ++i) if (predicate(get(i))) return true;
      return false;
    }
    const std::size_t n = strategy_.entries();
    for (std::size_t i = 0; i < n; ++i) if (predicate(get(i))) return true;
    return false;
  }

  // maybeHas: palette entries no longer used still count.
  template <class Pred>
  [[nodiscard]] bool maybe_has(Pred predicate) const {
    if (auto* s = std::get_if<Single>(&palette_)) return predicate(s->value);
    if (auto* l = std::get_if<List>(&palette_)) {
      for (std::uint32_t v : l->values) if (predicate(v)) return true;
      return false;
    }
    const std::size_t n = std::size_t(1) << std::min<std::uint8_t>(bits_, 31);
    for (std::size_t i = 0; i < n; ++i) if (predicate(static_cast<std::uint32_t>(i))) return true;
    return false;
  }

  // PalettedContainer.write: leading bits byte, palette entries (none for global), raw longs.
  [[nodiscard]] WirePalette to_wire() const {
    WirePalette w;
    w.bits = bits_;
    if (auto* s = std::get_if<Single>(&palette_)) w.palette.push_back(s->value);
    else if (auto* l = std::get_if<List>(&palette_)) w.palette = l->values;
    // Global => empty palette
    w.words = words_;
    return w;
  }

  // PalettedContainer.pack: distinct values in index order, indices re-encoded for saved bit width.
  [[nodiscard]] Packed pack() const {
    const std::size_t entries = strategy_.entries();
    if (auto u = uniform()) return Packed{std::vector<std::uint32_t>{*u}, 0, std::nullopt};
    std::vector<std::uint32_t> values;
    unpack(values);
    // palette_ids: first-occurrence order
    std::vector<std::uint32_t> palette;
    std::vector<std::uint32_t> ids;
    ids.reserve(entries);
    for (std::uint32_t v : values) {
      std::size_t id = palette.size();
      bool found = false;
      for (std::size_t i = 0; i < palette.size(); ++i) if (palette[i] == v) { id = i; found = true; break; }
      if (!found) palette.push_back(v);
      ids.push_back(static_cast<std::uint32_t>(id));
    }
    const PaletteConfig cfg = strategy_.config(ceil_log2(palette.size()));
    std::uint8_t bits = 0;
    switch (cfg.kind) {
    case PaletteConfigKind::Single: bits = 0; break;
    case PaletteConfigKind::List: bits = cfg.bits; break;
    case PaletteConfigKind::Global: bits = ceil_log2(palette.size()); break;
    }
    if (bits == 0) return Packed{palette, 0, std::nullopt};
    // pack words
    std::vector<std::uint64_t> words(storage_len(bits, entries), 0);
    const bool global = cfg.kind == PaletteConfigKind::Global;
    for (std::size_t i = 0; i < entries; ++i) {
      const std::uint32_t raw = global ? palette[ids[i]] : ids[i];
      write_word(words, bits, i, raw);
    }
    return Packed{palette, bits, words};
  }

  void unpack(std::vector<std::uint32_t>& out) const {
    out.assign(strategy_.entries(), 0);
    if (auto* s = std::get_if<Single>(&palette_)) {
      std::fill(out.begin(), out.end(), s->value);
      return;
    }
    const std::size_t bits = bits_;
    const std::size_t per = bits == 0 ? out.size() : 64 / bits;
    const std::uint64_t m = mask(bits);
    std::size_t idx = 0;
    for (std::uint64_t word : words_) {
      for (std::size_t slot = 0; slot < per && idx < out.size(); ++slot, ++idx) {
        const std::uint32_t raw = static_cast<std::uint32_t>((word >> (slot * bits)) & m);
        if (auto* l = std::get_if<List>(&palette_)) out[idx] = l->values[raw];
        else out[idx] = raw;
      }
    }
  }

private:
  struct Single { std::uint32_t value = 0; friend constexpr bool operator==(const Single&, const Single&) = default; };
  struct List { std::vector<std::uint32_t> values; friend bool operator==(const List&, const List&) = default; };
  struct Global { friend constexpr bool operator==(const Global&, const Global&) = default; };
  using Palette = std::variant<Single, List, Global>;

  [[nodiscard]] static std::uint64_t mask(std::size_t bits) { return bits == 0 ? 0 : ((1ULL << bits) - 1ULL); }

  [[nodiscard]] static std::uint32_t read_word(const std::vector<std::uint64_t>& words, std::uint8_t bits, std::size_t i) {
    if (bits == 0) return 0;
    const std::size_t per = 64 / bits;
    const std::size_t word = i / per;
    const std::size_t shift = (i % per) * bits;
    return static_cast<std::uint32_t>((words[word] >> shift) & mask(bits));
  }

  static void write_word(std::vector<std::uint64_t>& words, std::uint8_t bits, std::size_t i, std::uint32_t value) {
    if (bits == 0) return;
    const std::size_t per = 64 / bits;
    const std::size_t word = i / per;
    const std::size_t shift = (i % per) * bits;
    const std::uint64_t m = mask(bits);
    words[word] = (words[word] & ~(m << shift)) | (static_cast<std::uint64_t>(value) << shift);
  }

  [[nodiscard]] std::uint32_t id_for(std::uint32_t value) {
    if (auto* s = std::get_if<Single>(&palette_)) {
      if (s->value == value) return 0;
      return resize(1, value);
    }
    if (std::holds_alternative<Global>(palette_)) return value;
    auto& list = std::get<List>(palette_);
    for (std::size_t i = 0; i < list.values.size(); ++i) if (list.values[i] == value) return static_cast<std::uint32_t>(i);
    if (list.values.size() < (std::size_t(1) << bits_)) {
      list.values.push_back(value);
      return static_cast<std::uint32_t>(list.values.size() - 1);
    }
    return resize(static_cast<std::uint8_t>(bits_ + 1), value);
  }

  [[nodiscard]] std::uint32_t resize(std::uint8_t bits, std::uint32_t last) {
    const PaletteConfig cfg = strategy_.config(bits);
    const std::uint8_t storage_bits = strategy_.storage_bits(cfg);
    const std::size_t entries = strategy_.entries();

    Palette new_palette;
    switch (cfg.kind) {
    case PaletteConfigKind::Single: new_palette = Single{last}; break;
    case PaletteConfigKind::List: new_palette = List{}; break;
    case PaletteConfigKind::Global: new_palette = Global{}; break;
    }

    std::vector<std::uint64_t> words(storage_len(storage_bits, entries), 0);

    auto id_in = [&](std::uint32_t v) -> std::uint32_t {
      if (std::holds_alternative<Single>(new_palette)) return 0;
      if (std::holds_alternative<Global>(new_palette)) return v;
      auto& list = std::get<List>(new_palette);
      for (std::size_t i = 0; i < list.values.size(); ++i) if (list.values[i] == v) return static_cast<std::uint32_t>(i);
      list.values.push_back(v);
      return static_cast<std::uint32_t>(list.values.size() - 1);
    };

    if (auto* single = std::get_if<Single>(&palette_)) {
      const std::uint32_t id = id_in(single->value);
      if (storage_bits > 0 && id != 0) {
        for (std::size_t i = 0; i < entries; ++i) write_word(words, storage_bits, i, id);
      }
    } else {
      std::uint32_t last_old = 0xFFFFFFFFu, new_id = 0;
      for (std::size_t i = 0; i < entries; ++i) {
        const std::uint32_t old = read_word(words_, bits_, i);
        if (old != last_old) {
          last_old = old;
          std::uint32_t value = old;
          if (auto* l = std::get_if<List>(&palette_)) value = l->values[old];
          new_id = id_in(value);
        }
        if (storage_bits > 0) write_word(words, storage_bits, i, new_id);
      }
    }

    const std::uint32_t id = id_in(last);
    palette_ = std::move(new_palette);
    bits_ = storage_bits;
    words_ = std::move(words);
    return id;
  }

  void check_indices() const {
    auto* l = std::get_if<List>(&palette_);
    if (!l) return;
    const std::size_t len = l->values.size();
    const std::size_t entries = strategy_.entries();
    for (std::size_t i = 0; i < entries; ++i) {
      if (read_word(words_, bits_, i) >= len) throw std::invalid_argument("PalettedContainer bad index");
    }
  }

  [[nodiscard]] static std::pair<std::vector<std::uint32_t>, std::vector<std::uint32_t>>
  palette_ids(const std::vector<std::uint32_t>& values) {
    std::vector<std::uint32_t> palette;
    std::vector<std::uint32_t> ids;
    ids.reserve(values.size());
    for (std::uint32_t v : values) {
      std::size_t id = palette.size();
      bool found = false;
      for (std::size_t i = 0; i < palette.size(); ++i) if (palette[i] == v) { id = i; found = true; break; }
      if (!found) palette.push_back(v);
      ids.push_back(static_cast<std::uint32_t>(id));
    }
    return {palette, ids};
  }

  [[nodiscard]] static std::vector<std::uint64_t> pack_words(std::uint8_t bits, std::size_t entries,
                                                             const std::vector<std::uint32_t>& ids) {
    std::vector<std::uint64_t> words(storage_len(bits, entries), 0);
    for (std::size_t i = 0; i < entries; ++i) write_word(words, bits, i, ids[i]);
    return words;
  }

  [[nodiscard]] static PalettedContainer build(PalettedStrategy strategy, std::vector<std::uint32_t> palette,
                                               const std::vector<std::uint32_t>& ids) {
    const PaletteConfig cfg = strategy.config(ceil_log2(palette.size()));
    const std::size_t entries = strategy.entries();
    switch (cfg.kind) {
    case PaletteConfigKind::Single:
      return PalettedContainer(strategy, palette[0]);
    case PaletteConfigKind::List: {
      PalettedContainer result(strategy, 0);
      result.palette_ = List{std::move(palette)};
      result.bits_ = cfg.bits;
      result.words_ = pack_words(cfg.bits, entries, ids);
      return result;
    }
    case PaletteConfigKind::Global: {
      PalettedContainer result(strategy, 0);
      std::vector<std::uint32_t> values;
      values.reserve(entries);
      for (std::uint32_t id : ids) values.push_back(palette[id]);
      result.palette_ = Global{};
      result.bits_ = strategy.global_bits;
      result.words_ = pack_words(strategy.global_bits, entries, values);
      return result;
    }
    }
    return PalettedContainer(strategy, 0);
  }

  PalettedStrategy strategy_;
  std::uint8_t bits_ = 0;
  Palette palette_ = Single{0};
  std::vector<std::uint64_t> words_;
};

} // namespace facile::core
