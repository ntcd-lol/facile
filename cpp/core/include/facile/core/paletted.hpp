#pragma once

#include <cstdint>
#include <optional>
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
  struct Single { std::uint32_t value = 0; };
  struct List { std::vector<std::uint32_t> values; };
  struct Global {};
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

  PalettedStrategy strategy_;
  std::uint8_t bits_ = 0;
  Palette palette_ = Single{0};
  std::vector<std::uint64_t> words_;
};

} // namespace facile::core
