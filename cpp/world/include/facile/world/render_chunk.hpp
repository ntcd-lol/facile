#pragma once

// Parity port of horizon-client-render chunk render data structures.
// Kept separate from facile::world::Chunk/ChunkSection to avoid conflicting with the app draw path.

#include "facile/core/paletted.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace facile::world::render {

inline constexpr std::int32_t kMinY = -64;
inline constexpr std::int32_t kHeight = 384;
inline constexpr std::size_t kSections = static_cast<std::size_t>(kHeight / 16);

struct ColumnLayout {
  std::int32_t min_y = kMinY;
  std::size_t sections = kSections;

  static constexpr ColumnLayout vanilla() { return {kMinY, kSections}; }

  static ColumnLayout of_level(std::int32_t min_y, std::int32_t height) {
    const std::int32_t low = std::min(min_y, kMinY);
    const std::int32_t high = std::max(min_y + height, kMinY + kHeight);
    return {low, static_cast<std::size_t>((high - low) / 16)};
  }

  static constexpr std::int32_t kLowestY = -2032;
  static constexpr std::int32_t kHighestY = 2031;

  static ColumnLayout create(std::int32_t min_y, std::int32_t height) {
    if (min_y % 16 != 0 || height % 16 != 0)
      throw std::invalid_argument("min_y and height must be multiples of 16");
    if (height < 16) throw std::invalid_argument("height is below 16");
    if (min_y < kLowestY || static_cast<std::int64_t>(min_y) + height > static_cast<std::int64_t>(kHighestY) + 1)
      throw std::invalid_argument("min_y/height leaves valid range");
    return {min_y, static_cast<std::size_t>(height / 16)};
  }

  [[nodiscard]] std::int32_t min_y_value() const { return min_y; }
  [[nodiscard]] std::int32_t max_y() const { return min_y + height_value(); }
  [[nodiscard]] std::int32_t height_value() const { return static_cast<std::int32_t>(sections) * 16; }
  [[nodiscard]] std::size_t section_count() const { return sections; }

  [[nodiscard]] std::optional<std::size_t> section_index(std::int32_t y) const {
    const std::int64_t s = (static_cast<std::int64_t>(y) - static_cast<std::int64_t>(min_y)) >> 4;
    if (s < 0 || static_cast<std::size_t>(s) >= sections) return std::nullopt;
    return static_cast<std::size_t>(s);
  }
  [[nodiscard]] std::int32_t section_y(std::size_t index) const { return min_y + static_cast<std::int32_t>(index) * 16; }

  friend bool operator==(const ColumnLayout&, const ColumnLayout&) = default;
};

struct LevelShape {
  bool sky_light = true;
  bool has_ceiling = false;
  std::int32_t min_y = kMinY;
  std::int32_t height = kHeight;
  std::int32_t logical_height = kHeight;

  static LevelShape overworld() { return {true, false, kMinY, kHeight, kHeight}; }
  static LevelShape nether() { return {false, true, 0, 256, 128}; }
  static LevelShape end() { return {true, false, 0, 256, 256}; }

  static LevelShape create(std::int32_t min_y, std::int32_t height, std::int32_t logical_height, bool sky_light,
                           bool has_ceiling) {
    (void)ColumnLayout::create(min_y, height);
    if (logical_height < 0 || logical_height > height) throw std::invalid_argument("logical_height outside 0..=height");
    return {sky_light, has_ceiling, min_y, height, logical_height};
  }

  [[nodiscard]] std::int32_t max_y() const { return min_y + height; }
  [[nodiscard]] std::int32_t min_section() const { return min_y >> 4; }
  [[nodiscard]] std::size_t section_count() const { return static_cast<std::size_t>(height >> 4); }
  [[nodiscard]] bool has_section(std::int32_t y) const {
    const std::int32_t ms = min_section();
    return y >= ms && y < ms + static_cast<std::int32_t>(section_count());
  }
  [[nodiscard]] ColumnLayout column() const { return ColumnLayout::of_level(min_y, height); }
  friend bool operator==(const LevelShape&, const LevelShape&) = default;
};

struct LevelShapes {
  LevelShape overworld_shape = LevelShape::overworld();
  LevelShape nether_shape = LevelShape::nether();
  LevelShape end_shape = LevelShape::end();

  static LevelShapes vanilla() { return {}; }

  [[nodiscard]] const LevelShape& get(const std::string& id) const {
    if (id == "minecraft:the_nether") return nether_shape;
    if (id == "minecraft:the_end") return end_shape;
    return overworld_shape;
  }
  LevelShape& get_mut(const std::string& id) {
    if (id == "minecraft:the_nether") return nether_shape;
    if (id == "minecraft:the_end") return end_shape;
    return overworld_shape;
  }
  friend bool operator==(const LevelShapes&, const LevelShapes&) = default;
};

inline constexpr facile::core::PalettedStrategy kBiomeStrategy = facile::core::PalettedStrategy::biomes(8);

inline std::atomic<std::uint8_t>& block_bits_storage() {
  static std::atomic<std::uint8_t> bits{16};
  return bits;
}
inline std::atomic<std::uint32_t>& block_states_storage() {
  static std::atomic<std::uint32_t> states{0xFFFFFFFFu};
  return states;
}
inline facile::core::PalettedStrategy block_strategy() {
  return facile::core::PalettedStrategy::blocks(block_bits_storage().load(std::memory_order_relaxed));
}
inline bool known_block_state(std::uint32_t id) {
  return id < block_states_storage().load(std::memory_order_relaxed);
}
inline void set_block_states(std::size_t states) {
  std::uint8_t bits = 16;
  std::size_t n = states <= 1 ? 0 : states - 1;
  // ceil_log2(states)
  std::uint8_t b = 0;
  while ((std::size_t{1} << b) < states && b < 31) ++b;
  bits = std::max<std::uint8_t>(16, b);
  block_bits_storage().store(bits, std::memory_order_relaxed);
  block_states_storage().store(states > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<std::uint32_t>(states),
                               std::memory_order_relaxed);
  (void)n;
}

inline std::size_t index(std::int32_t x, std::int32_t y, std::int32_t z) {
  return static_cast<std::size_t>(((y & 15) << 8) | ((z & 15) << 4) | (x & 15));
}
inline std::size_t column_index(std::int32_t x, std::int32_t z) {
  return static_cast<std::size_t>(((z & 15) << 4) | (x & 15));
}

enum class LightKind : std::uint8_t { Uniform, Sky, Block, Full };

struct Light {
  LightKind kind = LightKind::Uniform;
  std::uint8_t uniform = 0xF0;
  std::array<std::uint8_t, 2048> layer{}; // nibble layer for Sky/Block
  std::uint8_t other = 0;                 // block light for Sky, sky light for Block
  std::unique_ptr<std::array<std::uint8_t, 4096>> full;

  Light() = default;
  static Light make_uniform(std::uint8_t v) { Light l; l.kind = LightKind::Uniform; l.uniform = v; return l; }
  static Light make_full_array(std::array<std::uint8_t, 4096> a) {
    Light l; l.kind = LightKind::Full; l.full = std::make_unique<std::array<std::uint8_t, 4096>>(a); return l;
  }

  Light(const Light& o) { *this = o; }
  Light& operator=(const Light& o) {
    if (this == &o) return *this;
    kind = o.kind; uniform = o.uniform; layer = o.layer; other = o.other;
    full = o.full ? std::make_unique<std::array<std::uint8_t, 4096>>(*o.full) : nullptr;
    return *this;
  }
  Light(Light&&) noexcept = default;
  Light& operator=(Light&&) noexcept = default;

  static std::uint8_t nibble_at(const std::array<std::uint8_t, 2048>& layer, std::size_t i) {
    return static_cast<std::uint8_t>((layer[i >> 1] >> ((i & 1) << 2)) & 15);
  }

  [[nodiscard]] std::uint8_t get(std::size_t i) const {
    switch (kind) {
    case LightKind::Uniform: return uniform;
    case LightKind::Sky: return static_cast<std::uint8_t>((nibble_at(layer, i) << 4) | other);
    case LightKind::Block: return static_cast<std::uint8_t>((other << 4) | nibble_at(layer, i));
    case LightKind::Full: return (*full)[i];
    }
    return 0;
  }

  static Light packed(std::array<std::uint8_t, 4096> light) {
    bool sky_varies = false, block_varies = false;
    const std::uint8_t first = light[0];
    for (std::uint8_t v : light) {
      const std::uint8_t d = static_cast<std::uint8_t>(v ^ first);
      sky_varies |= (d & 0xF0) != 0;
      block_varies |= (d & 0x0F) != 0;
    }
    if (!sky_varies && !block_varies) return make_uniform(first);
    if (sky_varies && !block_varies) {
      Light l; l.kind = LightKind::Sky; l.other = static_cast<std::uint8_t>(first & 0x0F);
      l.layer = pack_layer(light, 4); return l;
    }
    if (!sky_varies && block_varies) {
      Light l; l.kind = LightKind::Block; l.other = static_cast<std::uint8_t>(first >> 4);
      l.layer = pack_layer(light, 0); return l;
    }
    return make_full_array(light);
  }

  static Light from_slice(const std::array<std::uint8_t, 4096>& light) { return packed(light); }

  static std::array<std::uint8_t, 2048> pack_layer(const std::array<std::uint8_t, 4096>& light, unsigned shift) {
    std::array<std::uint8_t, 2048> layer{};
    for (std::size_t i = 0; i < 2048; ++i) {
      const std::uint8_t a = static_cast<std::uint8_t>((light[i * 2] >> shift) & 15);
      const std::uint8_t b = static_cast<std::uint8_t>((light[i * 2 + 1] >> shift) & 15);
      layer[i] = static_cast<std::uint8_t>(a | (b << 4));
    }
    return layer;
  }

  void copy_run(std::size_t at, std::uint8_t* out, std::size_t len) const {
    switch (kind) {
    case LightKind::Uniform: std::fill(out, out + len, uniform); break;
    case LightKind::Full: std::copy_n(full->data() + at, len, out); break;
    case LightKind::Sky:
      for (std::size_t k = 0; k < len; ++k) out[k] = static_cast<std::uint8_t>((nibble_at(layer, at + k) << 4) | other);
      break;
    case LightKind::Block:
      for (std::size_t k = 0; k < len; ++k) out[k] = static_cast<std::uint8_t>((other << 4) | nibble_at(layer, at + k));
      break;
    }
  }

  [[nodiscard]] std::array<std::uint8_t, 4096> to_array() const {
    std::array<std::uint8_t, 4096> a{};
    if (kind == LightKind::Full) return *full;
    if (kind == LightKind::Uniform) { a.fill(uniform); return a; }
    for (std::size_t i = 0; i < 4096; ++i) a[i] = get(i);
    return a;
  }

  [[nodiscard]] bool any(std::uint8_t mask) const {
    auto layer_any = [&](const std::array<std::uint8_t, 2048>& l) {
      return std::any_of(l.begin(), l.end(), [](std::uint8_t v) { return v != 0; });
    };
    switch (kind) {
    case LightKind::Uniform: return (uniform & mask) != 0;
    case LightKind::Sky: return (other & mask) != 0 || ((mask & 0xF0) != 0 && layer_any(layer));
    case LightKind::Block: return (((other << 4) & mask) != 0) || ((mask & 0x0F) != 0 && layer_any(layer));
    case LightKind::Full: return std::any_of(full->begin(), full->end(), [&](std::uint8_t v) { return (v & mask) != 0; });
    }
    return false;
  }

  [[nodiscard]] bool any_not(std::uint8_t mask, std::uint8_t v) const {
    switch (kind) {
    case LightKind::Uniform: return ((uniform ^ v) & mask) != 0;
    case LightKind::Full:
      return std::any_of(full->begin(), full->end(), [&](std::uint8_t u) { return ((u ^ v) & mask) != 0; });
    default:
      for (std::size_t i = 0; i < 4096; ++i) if (((get(i) ^ v) & mask) != 0) return true;
      return false;
    }
  }

  [[nodiscard]] std::size_t heap_bytes() const {
    switch (kind) {
    case LightKind::Uniform: return 0;
    case LightKind::Sky:
    case LightKind::Block: return 2048;
    case LightKind::Full: return 4096;
    }
    return 0;
  }

  [[nodiscard]] bool same_as(const Light& o) const {
    if (kind == o.kind) {
      switch (kind) {
      case LightKind::Uniform: return uniform == o.uniform;
      case LightKind::Full: return *full == *o.full;
      case LightKind::Sky:
      case LightKind::Block: return other == o.other && layer == o.layer;
      }
    }
    for (std::size_t i = 0; i < 4096; ++i) if (get(i) != o.get(i)) return false;
    return true;
  }
};

struct Heights {
  std::unique_ptr<std::array<std::atomic<std::int16_t>, 256>> heights;
  std::array<std::atomic<std::uint64_t>, 4> stale{};

  Heights() = default;
  Heights(const Heights& o) { *this = o; }
  Heights& operator=(const Heights& o) {
    if (this == &o) return *this;
    // Copy stale first (acquire), then heights - mirrors Rust clone.
    for (std::size_t i = 0; i < 4; ++i) stale[i].store(o.stale[i].load(std::memory_order_acquire), std::memory_order_relaxed);
    if (o.heights) {
      auto h = std::make_unique<std::array<std::atomic<std::int16_t>, 256>>();
      for (std::size_t i = 0; i < 256; ++i) (*h)[i].store((*o.heights)[i].load(std::memory_order_relaxed), std::memory_order_relaxed);
      heights = std::move(h);
    } else {
      heights.reset();
    }
    return *this;
  }
  Heights(Heights&&) noexcept = default;
  Heights& operator=(Heights&&) noexcept = default;

  void write(std::size_t i, std::int32_t y) {
    if (!heights) return;
    auto& bits = stale[i >> 6];
    const std::uint64_t bit = std::uint64_t{1} << (i & 63);
    const std::uint64_t cur = bits.load(std::memory_order_relaxed);
    if ((cur & bit) == 0 && y >= static_cast<std::int32_t>((*heights)[i].load(std::memory_order_relaxed)) - 1) {
      bits.store(cur | bit, std::memory_order_relaxed);
    }
  }
};

struct Section {
  facile::core::PalettedContainer blocks;
  facile::core::PalettedContainer biomes;
  Light light;

  Section()
      : blocks(block_strategy(), 0), biomes(kBiomeStrategy, 0), light(Light::make_uniform(0xF0)) {}

  [[nodiscard]] std::uint32_t get(std::size_t i) const { return blocks.get(i); }
  std::uint32_t set(std::size_t i, std::uint32_t v) { return blocks.set(i, v); }
  void unpack(std::vector<std::uint32_t>& out) const { blocks.unpack(out); }
  static facile::core::PalettedContainer from_blocks(const std::vector<std::uint32_t>& values) {
    return facile::core::PalettedContainer::from_values(block_strategy(), values);
  }
  [[nodiscard]] std::uint8_t light_at(std::size_t i) const { return light.get(i); }
  [[nodiscard]] bool is_uniform(std::uint32_t v) const { return blocks.is_uniform(v); }

  [[nodiscard]] bool same_as(const Section& other) const {
    return blocks.same_storage(other.blocks) && biomes.same_storage(other.biomes) && light.same_as(other.light);
  }

  void compact() {
    for (facile::core::PalettedContainer* c : {&blocks, &biomes}) {
      if (c->bits() != 0) {
        auto u = c->uniform();
        if (u) *c = facile::core::PalettedContainer(c->strategy(), *u);
      }
    }
    if (light.kind == LightKind::Full) {
      auto arr = *light.full;
      light = Light::packed(arr);
    }
  }
};

class Chunk {
public:
  std::int32_t x = 0, z = 0;
  std::vector<std::shared_ptr<Section>> sections;
  bool lit = false;
  bool light_loaded = false;
  bool fresh = false;
  bool generated = false;

  Chunk(std::int32_t x_, std::int32_t z_) : Chunk(x_, z_, ColumnLayout::vanilla()) {}
  Chunk(std::int32_t x_, std::int32_t z_, ColumnLayout layout)
      : x(x_), z(z_), min_y_(layout.min_y), surface_(), motion_blocking_() {
    auto empty = std::make_shared<Section>();
    sections.assign(layout.sections, empty);
  }

  static Chunk empty(std::int32_t x, std::int32_t z) { return Chunk(x, z); }
  static Chunk with_layout(std::int32_t x, std::int32_t z, ColumnLayout layout) { return Chunk(x, z, layout); }

  [[nodiscard]] std::int32_t min_y() const { return min_y_; }
  [[nodiscard]] ColumnLayout layout() const { return {min_y_, sections.size()}; }
  [[nodiscard]] std::int32_t max_y() const { return min_y_ + static_cast<std::int32_t>(sections.size()) * 16; }
  [[nodiscard]] std::optional<std::size_t> section_index_for_y(std::int32_t y) const {
    return layout().section_index(y);
  }

  [[nodiscard]] std::uint32_t get(std::int32_t bx, std::int32_t by, std::int32_t bz) const {
    auto si = section_index_for_y(by);
    if (!si) return 0;
    return sections[*si]->get(index(bx, by, bz));
  }

  [[nodiscard]] std::optional<std::int32_t> highest(std::uint32_t skip, const std::function<bool(std::int32_t)>& matches) const {
    for (std::size_t s = sections.size(); s > 0; --s) {
      const std::size_t si = s - 1;
      if (sections[si]->is_uniform(skip)) continue;
      const std::int32_t base = min_y_ + static_cast<std::int32_t>(si) * 16;
      for (std::int32_t dy = 15; dy >= 0; --dy) {
        std::int32_t y = base + dy;
        if (matches(y)) return y;
      }
    }
    return std::nullopt;
  }

  std::uint32_t set(std::int32_t bx, std::int32_t by, std::int32_t bz, std::uint32_t v) {
    auto si = section_index_for_y(by);
    if (!si) return v;
    auto& sec = sections[*si];
    if (sec.use_count() != 1) sec = std::make_shared<Section>(*sec);
    const std::uint32_t previous = sec->set(index(bx, by, bz), v);
    if (previous != v) {
      const std::size_t col = column_index(bx, bz);
      surface_.write(col, by);
      motion_blocking_.write(col, by);
    }
    return previous;
  }

  void replace_blocks(std::size_t s, const std::vector<std::uint32_t>& values) {
    auto& sec = sections[s];
    if (sec.use_count() != 1) sec = std::make_shared<Section>(*sec);
    sec->blocks = Section::from_blocks(values);
    sec->compact();
    surface_ = Heights{};
    motion_blocking_ = Heights{};
  }

  [[nodiscard]] std::int32_t world_surface(std::int32_t bx, std::int32_t bz, const std::function<bool(std::uint32_t)>& is_air) const {
    return height(surface_, bx, bz, [&](std::uint32_t v) { return !is_air(v); });
  }
  [[nodiscard]] std::int32_t motion_blocking(std::int32_t bx, std::int32_t bz, const std::function<bool(std::uint32_t)>& blocks) const {
    return height(motion_blocking_, bx, bz, blocks);
  }

  [[nodiscard]] std::uint8_t light_at(std::int32_t bx, std::int32_t by, std::int32_t bz) const {
    auto si = section_index_for_y(by);
    if (!si) return by < min_y_ ? 0 : 0xF0;
    return sections[*si]->light_at(index(bx, by, bz));
  }

  struct SectionAtResult {
    const Section* section = nullptr;
    std::uint8_t outside_light = 0;
  };
  [[nodiscard]] SectionAtResult section_at(std::int32_t by) const {
    auto si = section_index_for_y(by);
    if (si) return {sections[*si].get(), 0};
    return {nullptr, static_cast<std::uint8_t>(by < min_y_ ? 0 : 0xF0)};
  }

  [[nodiscard]] std::uint16_t biome(std::int32_t bx, std::int32_t by, std::int32_t bz) const {
    const std::int32_t qy = std::clamp((by - min_y_) >> 2, 0, static_cast<std::int32_t>(sections.size()) * 4 - 1);
    const std::size_t si = static_cast<std::size_t>(qy >> 2);
    const std::size_t idx = static_cast<std::size_t>(((qy & 3) << 4) | (((bz & 15) >> 2) << 2) | ((bx & 15) >> 2));
    return static_cast<std::uint16_t>(sections[si]->biomes.get(idx));
  }
  void set_biome_cell(std::int32_t qx, std::int32_t qy, std::int32_t qz, std::uint16_t biome) {
    const std::size_t si = static_cast<std::size_t>(qy >> 2);
    auto& sec = sections[si];
    if (sec.use_count() != 1) sec = std::make_shared<Section>(*sec);
    const std::size_t idx = static_cast<std::size_t>(((qy & 3) << 4) | ((qz & 3) << 2) | (qx & 3));
    sec->biomes.set(idx, static_cast<std::uint32_t>(biome));
  }

public:
  Chunk(const Chunk& o)
      : x(o.x), z(o.z), sections(o.sections), lit(o.lit), light_loaded(o.light_loaded), fresh(o.fresh), generated(o.generated),
        min_y_(o.min_y_), surface_(o.surface_), motion_blocking_(o.motion_blocking_) {}
  Chunk& operator=(const Chunk& o) {
    if (this == &o) return *this;
    x = o.x; z = o.z; sections = o.sections; lit = o.lit; light_loaded = o.light_loaded; fresh = o.fresh; generated = o.generated;
    min_y_ = o.min_y_; surface_ = o.surface_; motion_blocking_ = o.motion_blocking_;
    return *this;
  }
  Chunk(Chunk&&) noexcept = default;
  Chunk& operator=(Chunk&&) noexcept = default;

private:
  std::int32_t min_y_;
  mutable Heights surface_;
  mutable Heights motion_blocking_;
  mutable std::mutex heights_mu_;

  void ensure_heights(Heights& map, const std::function<bool(std::uint32_t)>& counts) const {
    if (map.heights) return;
    std::lock_guard<std::mutex> lk(heights_mu_);
    if (map.heights) return;
    auto h = std::make_unique<std::array<std::atomic<std::int16_t>, 256>>();
    auto built = prime(counts);
    for (std::size_t i = 0; i < 256; ++i) (*h)[i].store(built[i], std::memory_order_relaxed);
    map.heights = std::move(h);
    for (auto& s : map.stale) s.store(0, std::memory_order_relaxed);
  }

  [[nodiscard]] std::int32_t height(Heights& map, std::int32_t bx, std::int32_t bz, const std::function<bool(std::uint32_t)>& counts) const {
    ensure_heights(map, counts);
    const std::size_t i = column_index(bx, bz);
    const std::size_t word = i >> 6;
    const std::uint64_t bit = std::uint64_t{1} << (i & 63);
    if ((map.stale[word].load(std::memory_order_acquire) & bit) != 0) {
      const std::int16_t hgt = column_height(i, counts);
      (*map.heights)[i].store(hgt, std::memory_order_relaxed);
      map.stale[word].fetch_and(~bit, std::memory_order_release);
      return static_cast<std::int32_t>(hgt);
    }
    return static_cast<std::int32_t>((*map.heights)[i].load(std::memory_order_relaxed));
  }

  [[nodiscard]] std::int16_t column_height(std::size_t col, const std::function<bool(std::uint32_t)>& counts) const {
    for (std::size_t s = sections.size(); s > 0; --s) {
      const std::size_t si = s - 1;
      auto u = sections[si]->blocks.uniform();
      if (u && !counts(*u)) continue;
      const std::int32_t base = min_y_ + static_cast<std::int32_t>(si) * 16;
      for (int dy = 15; dy >= 0; --dy) {
        if (counts(sections[si]->blocks.get(static_cast<std::size_t>(dy << 8 | col)))) {
          return static_cast<std::int16_t>(base + dy + 1);
        }
      }
    }
    return static_cast<std::int16_t>(min_y_);
  }

  [[nodiscard]] std::array<std::int16_t, 256> prime(const std::function<bool(std::uint32_t)>& counts) const {
    std::array<std::int16_t, 256> surface{};
    surface.fill(static_cast<std::int16_t>(min_y_));
    std::array<bool, 256> found{};
    std::size_t left = 256;
    std::vector<std::uint32_t> values(4096);
    for (std::size_t s = sections.size(); s > 0 && left > 0; --s) {
      const std::size_t si = s - 1;
      auto u = sections[si]->blocks.uniform();
      if (u && !counts(*u)) continue;
      sections[si]->unpack(values);
      const std::int32_t base = min_y_ + static_cast<std::int32_t>(si) * 16;
      for (std::size_t i = 0; i < 256; ++i) {
        if (found[i]) continue;
        for (int dy = 15; dy >= 0; --dy) {
          if (counts(values[static_cast<std::size_t>(dy << 8 | i)])) {
            surface[i] = static_cast<std::int16_t>(base + dy + 1);
            found[i] = true;
            --left;
            break;
          }
        }
      }
    }
    return surface;
  }
};

} // namespace facile::world::render
