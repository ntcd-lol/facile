#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::world::light {

inline constexpr std::size_t kW = 48;
inline constexpr std::uint16_t kEmptyFace = 0;
inline constexpr std::uint16_t kFullFace = 1;

struct Cell {
  std::uint8_t dampening = 0;
  std::uint8_t emission = 0;
  bool shaped = false;
  std::array<std::uint16_t, 6> faces{};
};

inline constexpr std::array<std::array<int, 3>, 6> kOffsets = {{
    {0, -1, 0},
    {0, 1, 0},
    {0, 0, -1},
    {0, 0, 1},
    {-1, 0, 0},
    {1, 0, 0},
}};

class LightTables {
public:
  LightTables() = default;

  static LightTables simple(std::vector<Cell> cells) {
    LightTables t;
    t.cells_ = std::move(cells);
    t.occludes_ = {false, true, true, true};
    t.faces_ = 2;
    rebuild_cache(t);
    return t;
  }

  static LightTables from_parts(std::vector<Cell> cells, std::vector<bool> occludes, std::size_t faces) {
    LightTables t;
    t.cells_ = std::move(cells);
    t.occludes_ = std::move(occludes);
    t.faces_ = faces;
    rebuild_cache(t);
    return t;
  }

  [[nodiscard]] bool blocked(std::size_t from, std::size_t to, std::size_t direction) const {
    const Cell& a = cells_[from];
    const Cell& b = cells_[to];
    if (!a.shaped && !b.shaped) return false;
    const std::size_t fa = a.faces[direction];
    const std::size_t fb = b.faces[direction ^ 1];
    return occludes_[fa * faces_ + fb];
  }

  [[nodiscard]] bool packed_blocked(std::uint16_t a, std::uint16_t b, std::size_t direction) const {
    return (block_masks_[(a >> 4) * types_ + (b >> 4)] & (1u << direction)) != 0;
  }

  [[nodiscard]] bool edge_occluded(std::size_t top, std::size_t bottom) const {
    return cells_[bottom].dampening != 0 || blocked(top, bottom, 0 /* Down */);
  }

  [[nodiscard]] bool packed_edge_occluded(std::uint16_t top, std::uint16_t bottom) const {
    return (bottom & 0xFu) != 0 || (((top | bottom) != 0) && packed_blocked(top, bottom, 0 /* Down */));
  }

  [[nodiscard]] std::uint8_t emission(std::uint32_t state) const { return cells_[state].emission; }
  [[nodiscard]] std::uint8_t dampening(std::uint32_t state) const { return cells_[state].dampening; }

  [[nodiscard]] bool differs(std::uint32_t old_state, std::uint32_t new_state) const {
    const Cell& a = cells_[old_state];
    const Cell& b = cells_[new_state];
    return old_state != new_state && (a.dampening != b.dampening || a.emission != b.emission || a.shaped || b.shaped);
  }

  [[nodiscard]] const std::vector<std::uint32_t>& info() const { return info_; }
  [[nodiscard]] const std::vector<std::uint16_t>& packed() const { return packed_; }
  [[nodiscard]] const std::vector<std::uint8_t>& block_masks() const { return block_masks_; }
  [[nodiscard]] std::size_t types() const { return types_; }
  [[nodiscard]] const std::vector<Cell>& cells() const { return cells_; }
  [[nodiscard]] const std::vector<bool>& occludes() const { return occludes_; }
  [[nodiscard]] std::size_t faces() const { return faces_; }

private:
  static void rebuild_cache(LightTables& t) {
    struct Config {
      bool shaped = false;
      std::array<std::uint16_t, 6> faces{};
      bool operator==(const Config& o) const { return shaped == o.shaped && faces == o.faces; }
    };
    struct ConfigHash {
      std::size_t operator()(const Config& c) const noexcept {
        std::size_t h = c.shaped ? 1u : 0u;
        for (std::uint16_t f : c.faces) h = h * 1315423911u ^ static_cast<std::size_t>(f);
        return h;
      }
    };

    Config empty{false, {kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace, kEmptyFace}};
    std::unordered_map<Config, std::uint16_t, ConfigHash> by_config;
    by_config.emplace(empty, static_cast<std::uint16_t>(0));
    std::vector<Config> configs;
    configs.push_back(empty);

    std::vector<std::uint32_t> info(t.cells_.size(), 0);
    for (std::size_t id = 0; id < t.cells_.size(); ++id) {
      const Cell& cell = t.cells_[id];
      Config key{cell.shaped, cell.faces};
      auto it = by_config.find(key);
      std::uint16_t ty;
      if (it == by_config.end()) {
        ty = static_cast<std::uint16_t>(configs.size());
        configs.push_back(key);
        by_config.emplace(key, ty);
      } else {
        ty = it->second;
      }
      const std::uint32_t packed = (static_cast<std::uint32_t>(ty) << 4) | static_cast<std::uint32_t>(std::min<std::uint8_t>(cell.dampening, 15));
      info[id] = (static_cast<std::uint32_t>(std::min<std::uint8_t>(cell.emission, 15)) << 16) | packed;
    }

    const std::size_t types = configs.size();
    if (types > 4096) throw std::runtime_error("light tables: too many cell configurations");
    if (!info.empty() && info[0] != 0) throw std::runtime_error("state 0 (air) must hold no light info");

    std::vector<std::uint8_t> block_masks(types * types, 0);
    for (std::size_t a = 0; a < types; ++a) {
      for (std::size_t b = 0; b < types; ++b) {
        const bool shaped_a = configs[a].shaped;
        const bool shaped_b = configs[b].shaped;
        const auto& faces_a = configs[a].faces;
        const auto& faces_b = configs[b].faces;
        if (!shaped_a && !shaped_b) continue;
        std::uint8_t mask = 0;
        for (std::size_t d = 0; d < 6; ++d) {
          if (t.occludes_[static_cast<std::size_t>(faces_a[d]) * t.faces_ + static_cast<std::size_t>(faces_b[d ^ 1])]) {
            mask |= static_cast<std::uint8_t>(1u << d);
          }
        }
        block_masks[a * types + b] = mask;
      }
    }

    t.types_ = types;
    t.packed_.resize(info.size());
    for (std::size_t i = 0; i < info.size(); ++i) t.packed_[i] = static_cast<std::uint16_t>(info[i] & 0xFFFFu);
    t.info_ = std::move(info);
    t.block_masks_ = std::move(block_masks);
  }

  std::vector<Cell> cells_;
  std::vector<bool> occludes_;
  std::size_t faces_ = 0;
  std::size_t types_ = 0;
  std::vector<std::uint32_t> info_;
  std::vector<std::uint16_t> packed_;
  std::vector<std::uint8_t> block_masks_;
};

struct LightNibbleLayer {
  std::array<std::uint8_t, 2048> bytes{};
  [[nodiscard]] std::uint8_t get(std::size_t i) const { return (bytes[i >> 1] >> ((i & 1) * 4)) & 0xFu; }
  void set(std::size_t i, std::uint8_t value) {
    const std::size_t idx = i >> 1;
    const std::uint8_t shift = static_cast<std::uint8_t>((i & 1) * 4);
    bytes[idx] = static_cast<std::uint8_t>((bytes[idx] & ~(0xFu << shift)) | ((value & 0xFu) << shift));
  }
};

inline std::uint8_t nibble_at(const std::uint8_t* layer, std::size_t i) {
  return static_cast<std::uint8_t>((layer[i >> 1] >> ((i & 1) * 4)) & 0xFu);
}

using Pos = std::tuple<std::int32_t, std::int32_t, std::int32_t>;

struct PosHash {
  std::size_t operator()(const Pos& p) const noexcept {
    const auto x = static_cast<std::uint32_t>(std::get<0>(p));
    const auto y = static_cast<std::uint32_t>(std::get<1>(p));
    const auto z = static_cast<std::uint32_t>(std::get<2>(p));
    std::size_t h = x * 73856093u;
    h ^= y * 19349663u;
    h ^= z * 83492791u;
    return h;
  }
};

class LightChanges {
public:
  void keyed(std::int32_t min_y, std::int32_t sections) {
    // sections count is enough to validate layout consistency in tests.
    if (!sections_.empty()) {
      if (min_y_ != min_y || sections_count_ != sections) throw std::runtime_error("layout mismatch");
    }
    min_y_ = min_y;
    sections_count_ = sections;
  }

  void push(Pos p) {
    const auto [x, y, z] = p;
    const Pos key{x >> 4, (y - min_y_) >> 4, z >> 4};
    sections_[key] |= (1u << class_of(x, y, z));
  }

  void add(Pos key, std::uint32_t classes) { sections_[key] |= classes; }

  [[nodiscard]] static std::uint32_t class_of(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto axis = [](std::int32_t v) -> std::uint32_t {
      const std::int32_t m = v & 15;
      if (m == 0) return 0;
      if (m == 15) return 2;
      return 1;
    };
    return axis(x) + 3u * axis(y) + 9u * axis(z);
  }

  template <class T>
  [[nodiscard]] static std::uint32_t classes_differing(const std::array<T, 4096>& a, const std::array<T, 4096>& b) {
    std::uint32_t classes = 0;
    for (std::size_t row = 0; row < 256; ++row) {
      const std::size_t base = row * 16;
      bool same = true;
      for (std::size_t x = 0; x < 16; ++x) {
        if (!(a[base + x] == b[base + x])) { same = false; break; }
      }
      if (same) continue;
      const std::int32_t y = static_cast<std::int32_t>(row >> 4);
      const std::int32_t z = static_cast<std::int32_t>(row & 15);
      for (std::size_t x = 0; x < 16; ++x) {
        if (!(a[base + x] == b[base + x])) classes |= (1u << class_of(static_cast<std::int32_t>(x), y, z));
      }
    }
    return classes;
  }

  [[nodiscard]] bool is_empty() const { return sections_.empty(); }

  [[nodiscard]] std::vector<Pos> sections() const {
    std::vector<Pos> out;
    out.reserve(sections_.size());
    for (const auto& kv : sections_) out.push_back(kv.first);
    return out;
  }

  void dirty_sections(const std::function<void(Pos)>& out) const {
    static constexpr std::array<std::uint32_t, 27> kReach = []() {
      std::array<std::uint32_t, 27> reach{};
      for (std::uint32_t cls = 0; cls < 27; ++cls) {
        const std::array<std::uint32_t, 3> axis = {cls % 3u, (cls / 3u) % 3u, cls / 9u};
        for (std::uint32_t offset = 0; offset < 27; ++offset) {
          const std::array<std::uint32_t, 3> d = {offset % 3u, (offset / 3u) % 3u, offset / 9u};
          if ((d[0] == 1 || d[0] == axis[0]) && (d[1] == 1 || d[1] == axis[1]) && (d[2] == 1 || d[2] == axis[2])) {
            reach[cls] |= (1u << offset);
          }
        }
      }
      return reach;
    }();

    const std::int32_t max_sections = sections_count_;
    for (const auto& kv : sections_) {
      const auto [x, sy, z] = kv.first;
      std::uint32_t classes = kv.second;
      std::uint32_t offsets = 0;
      while (classes != 0) {
        const std::uint32_t bit = static_cast<std::uint32_t>(std::countr_zero(classes));
        offsets |= kReach[bit];
        classes &= classes - 1;
      }
      while (offsets != 0) {
        const std::uint32_t o = static_cast<std::uint32_t>(std::countr_zero(offsets));
        offsets &= offsets - 1;
        const std::int32_t s = sy + static_cast<std::int32_t>((o / 3u) % 3u) - 1;
        if (s >= 0 && s < max_sections) {
          out(Pos{x + static_cast<std::int32_t>(o % 3u) - 1, s, z + static_cast<std::int32_t>(o / 9u) - 1});
        }
      }
    }
  }

  [[nodiscard]] const std::unordered_map<Pos, std::uint32_t, PosHash>& raw() const { return sections_; }

private:
  std::unordered_map<Pos, std::uint32_t, PosHash> sections_;
  std::int32_t min_y_ = -64;
  std::int32_t sections_count_ = 24;
};

inline std::vector<std::pair<std::int32_t, std::int32_t>> beside_unlit(
    const LightChanges& changed, const std::function<bool(std::int32_t, std::int32_t)>& unlit) {
  std::vector<std::pair<std::int32_t, std::int32_t>> columns;
  for (const auto& s : changed.sections()) columns.emplace_back(std::get<0>(s), std::get<2>(s));
  std::sort(columns.begin(), columns.end());
  columns.erase(std::unique(columns.begin(), columns.end()), columns.end());
  columns.erase(std::remove_if(columns.begin(), columns.end(), [&](const auto& c) {
                  for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) {
                      if (dx == 0 && dz == 0) continue;
                      if (unlit(c.first + dx, c.second + dz)) return false;
                    }
                  }
                  return true;
                }),
                columns.end());
  return columns;
}

inline constexpr std::int32_t kMinY = -64;
inline constexpr int kHeight = 384;
inline constexpr std::size_t kSections = 24;

struct ColumnLayout {
  std::int32_t min_y = kMinY;
  std::size_t sections = kSections;

  static constexpr ColumnLayout vanilla() { return {kMinY, kSections}; }
  static ColumnLayout of(std::int32_t min_y, std::int32_t height) {
    ColumnLayout l{min_y, static_cast<std::size_t>(height / 16)};
    return l;
  }
  [[nodiscard]] std::int32_t min_y_value() const { return min_y; }
  [[nodiscard]] std::int32_t max_y() const { return min_y + static_cast<std::int32_t>(sections) * 16; }
  [[nodiscard]] std::int32_t height() const { return static_cast<std::int32_t>(sections) * 16; }
  [[nodiscard]] std::size_t section_count() const { return sections; }
  [[nodiscard]] std::optional<std::size_t> section_index(std::int32_t y) const {
    const std::int64_t rel = static_cast<std::int64_t>(y) - static_cast<std::int64_t>(min_y);
    if (rel < 0) return std::nullopt;
    const std::size_t s = static_cast<std::size_t>(rel >> 4);
    if (s >= sections) return std::nullopt;
    return s;
  }
  bool operator==(const ColumnLayout& o) const { return min_y == o.min_y && sections == o.sections; }
};

[[nodiscard]] inline std::size_t block_index(std::int32_t x, std::int32_t y, std::int32_t z) {
  return static_cast<std::size_t>(((y & 15) << 8) | ((z & 15) << 4) | (x & 15));
}

struct Light {
  enum class Kind : std::uint8_t { Uniform, Sky, Block, Full };
  Kind kind = Kind::Uniform;
  std::uint8_t uniform = 0xF0;
  std::uint8_t other = 0; // block for Sky, sky for Block
  std::shared_ptr<std::array<std::uint8_t, 2048>> layer;
  std::shared_ptr<std::array<std::uint8_t, 4096>> full;

  static Light make_uniform(std::uint8_t v) { Light l; l.kind = Kind::Uniform; l.uniform = v; return l; }
  static Light make_full(std::array<std::uint8_t, 4096> data) {
    Light l; l.kind = Kind::Full; l.full = std::make_shared<std::array<std::uint8_t, 4096>>(data); return l;
  }
  static Light make_full_box(std::shared_ptr<std::array<std::uint8_t, 4096>> data) {
    Light l; l.kind = Kind::Full; l.full = std::move(data); return l;
  }

  [[nodiscard]] std::uint8_t get(std::size_t i) const {
    switch (kind) {
    case Kind::Uniform: return uniform;
    case Kind::Sky: return static_cast<std::uint8_t>((nibble_at(layer->data(), i) << 4) | other);
    case Kind::Block: return static_cast<std::uint8_t>((other << 4) | nibble_at(layer->data(), i));
    case Kind::Full: return (*full)[i];
    }
    return 0;
  }

  static Light packed(std::array<std::uint8_t, 4096> data) { return from_slice(data.data()); }
  static Light packed_shared(std::shared_ptr<std::array<std::uint8_t, 4096>> data) {
    auto cls = classify(*data);
    if (!cls.sky_varies && !cls.block_varies) return make_uniform(cls.first);
    if (cls.sky_varies && !cls.block_varies) return make_sky(pack_layer_ptr(data->data(), 4), static_cast<std::uint8_t>(cls.first & 0xFu));
    if (!cls.sky_varies && cls.block_varies) return make_block(pack_layer_ptr(data->data(), 0), static_cast<std::uint8_t>(cls.first >> 4));
    Light l; l.kind = Kind::Full; l.full = std::move(data); return l;
  }

  static Light from_slice(const std::uint8_t* data) {
    auto cls = classify_ptr(data);
    if (!cls.sky_varies && !cls.block_varies) return make_uniform(cls.first);
    if (cls.sky_varies && !cls.block_varies) return make_sky(pack_layer_ptr(data, 4), static_cast<std::uint8_t>(cls.first & 0xFu));
    if (!cls.sky_varies && cls.block_varies) return make_block(pack_layer_ptr(data, 0), static_cast<std::uint8_t>(cls.first >> 4));
    std::array<std::uint8_t, 4096> arr{};
    std::memcpy(arr.data(), data, 4096);
    return make_full(arr);
  }

  [[nodiscard]] std::array<std::uint8_t, 4096> to_array() const {
    std::array<std::uint8_t, 4096> out{};
    switch (kind) {
    case Kind::Uniform: out.fill(uniform); break;
    case Kind::Full: out = *full; break;
    case Kind::Sky:
    case Kind::Block:
      for (std::size_t i = 0; i < 4096; ++i) out[i] = get(i);
      break;
    }
    return out;
  }

  bool operator==(const Light& o) const {
    if (kind != o.kind) return false;
    switch (kind) {
    case Kind::Uniform: return uniform == o.uniform;
    case Kind::Sky:
    case Kind::Block: return other == o.other && *layer == *o.layer;
    case Kind::Full: return *full == *o.full;
    }
    return false;
  }
  bool operator!=(const Light& o) const { return !(*this == o); }

private:
  struct Classify { bool sky_varies; bool block_varies; std::uint8_t first; };
  static Classify classify(const std::array<std::uint8_t, 4096>& light) { return classify_ptr(light.data()); }
  static Classify classify_ptr(const std::uint8_t* light) {
    const std::uint8_t first = light[0];
    bool sky_varies = false, block_varies = false;
    for (std::size_t i = 0; i < 4096; ++i) {
      const std::uint8_t d = static_cast<std::uint8_t>(light[i] ^ first);
      sky_varies |= (d & 0xF0u) != 0;
      block_varies |= (d & 0x0Fu) != 0;
    }
    return {sky_varies, block_varies, first};
  }
  static std::shared_ptr<std::array<std::uint8_t, 2048>> pack_layer_ptr(const std::uint8_t* light, unsigned shift) {
    auto layer = std::make_shared<std::array<std::uint8_t, 2048>>();
    for (std::size_t i = 0; i < 2048; ++i) {
      const std::uint8_t a = static_cast<std::uint8_t>((light[i * 2] >> shift) & 0xFu);
      const std::uint8_t b = static_cast<std::uint8_t>((light[i * 2 + 1] >> shift) & 0xFu);
      (*layer)[i] = static_cast<std::uint8_t>(a | (b << 4));
    }
    return layer;
  }
  static Light make_sky(std::shared_ptr<std::array<std::uint8_t, 2048>> layer, std::uint8_t block) {
    Light l; l.kind = Kind::Sky; l.layer = std::move(layer); l.other = block; return l;
  }
  static Light make_block(std::shared_ptr<std::array<std::uint8_t, 2048>> layer, std::uint8_t sky) {
    Light l; l.kind = Kind::Block; l.layer = std::move(layer); l.other = sky; return l;
  }
};

struct Section {
  std::vector<std::uint32_t> blocks; // 4096 entries, simple array for deterministic tests
  Light light = Light::make_uniform(0xF0);

  Section() : blocks(4096, 0u) {}

  [[nodiscard]] std::uint32_t get_block(std::size_t i) const { return blocks[i]; }
  void set_block(std::size_t i, std::uint32_t state) { blocks[i] = state; }
  [[nodiscard]] bool is_uniform(std::uint32_t state) const {
    for (std::uint32_t b : blocks) if (b != state) return false;
    return true;
  }
  [[nodiscard]] std::uint8_t light_at(std::size_t i) const { return light.get(i); }
};

struct Chunk {
  std::int32_t x = 0;
  std::int32_t z = 0;
  ColumnLayout layout = ColumnLayout::vanilla();
  std::vector<std::shared_ptr<Section>> sections;
  bool lit = false;
  bool light_loaded = false;

  Chunk() = default;
  Chunk(std::int32_t cx, std::int32_t cz, ColumnLayout l = ColumnLayout::vanilla()) : x(cx), z(cz), layout(l) {
    sections.resize(l.sections);
    for (auto& s : sections) s = std::make_shared<Section>();
  }

  static Chunk empty(std::int32_t cx, std::int32_t cz) { return Chunk(cx, cz, ColumnLayout::vanilla()); }
  static Chunk with_layout(std::int32_t cx, std::int32_t cz, ColumnLayout l) { return Chunk(cx, cz, l); }

  [[nodiscard]] std::uint32_t get(std::int32_t lx, std::int32_t y, std::int32_t lz) const {
    auto si = layout.section_index(y);
    if (!si) return 0;
    return sections[*si]->get_block(block_index(lx, y, lz));
  }
  void set(std::int32_t lx, std::int32_t y, std::int32_t lz, std::uint32_t state) {
    auto si = layout.section_index(y);
    if (!si) return;
    ensure_unique(*si);
    sections[*si]->set_block(block_index(lx, y, lz), state);
  }
  [[nodiscard]] std::uint8_t light_at(std::int32_t lx, std::int32_t y, std::int32_t lz) const {
    auto si = layout.section_index(y);
    if (!si) return 0xF0;
    return sections[*si]->light_at(block_index(lx, y, lz));
  }
  void ensure_unique(std::size_t si) {
    if (!sections[si]) sections[si] = std::make_shared<Section>();
    if (sections[si].use_count() > 1) sections[si] = std::make_shared<Section>(*sections[si]);
  }
};

struct At { std::size_t x, y, z; std::size_t row(std::size_t r) const { return (y + (r >> 4)) * (kW * kW) + (z + (r & 15)) * kW + x; } };

struct SectionScratch {
  std::array<std::uint16_t, 4096> stage{};
  std::array<std::uint32_t, 4096> stage32{};
  std::vector<std::uint32_t> info;
  std::vector<std::uint16_t> packed;
};

struct LightScratch {
  std::vector<std::uint16_t> states;
  std::vector<std::uint8_t> sky;
  std::vector<std::uint8_t> block;
  std::vector<std::uint32_t> queue;
  std::vector<std::uint32_t> sky_queue;
  std::vector<bool> present;
  std::vector<std::int32_t> lowest;
  SectionScratch section;
  void clear_queues() {
    constexpr std::size_t kMax = 65536;
    queue.clear();
    if (queue.capacity() > kMax) queue.shrink_to_fit();
    sky_queue.clear();
    if (sky_queue.capacity() > kMax) sky_queue.shrink_to_fit();
  }
};

inline void states_of(const Section& section, const LightTables& tables, At at,
                      std::uint16_t* states, std::uint8_t* block, std::vector<std::uint32_t>& queue,
                      SectionScratch& scratch) {
  bool uniform = section.is_uniform(section.blocks[0]);
  if (uniform) {
    const std::uint32_t info = tables.info()[section.blocks[0]];
    for (int ly = 0; ly < 16; ++ly) {
      std::size_t p = at.row(static_cast<std::size_t>(ly) << 4);
      for (int lz = 0; lz < 16; ++lz) {
        std::fill(states + p, states + p + 16, static_cast<std::uint16_t>(info & 0xFFFFu));
        if (info > 0xFFFFu) {
          const std::uint8_t em = static_cast<std::uint8_t>(info >> 16);
          for (int x = 0; x < 16; ++x) { block[p + x] = em; queue.push_back(static_cast<std::uint32_t>(p + x)); }
        }
        p += kW;
      }
    }
    return;
  }

  // General path: build per-cell info by direct lookup.
  bool emits = false;
  for (std::size_t i = 0; i < 4096; ++i) {
    const std::uint32_t info = tables.info()[section.blocks[i]];
    scratch.stage32[i] = info;
    emits |= info > 0xFFFFu;
  }
  if (emits) {
    for (int ly = 0; ly < 16; ++ly) {
      std::size_t p = at.row(static_cast<std::size_t>(ly) << 4);
      for (int lz = 0; lz < 16; ++lz) {
        const std::size_t i = (static_cast<std::size_t>(ly) << 8) | (static_cast<std::size_t>(lz) << 4);
        for (int x = 0; x < 16; ++x) {
          const std::uint32_t info = scratch.stage32[i + x];
          states[p + x] = static_cast<std::uint16_t>(info & 0xFFFFu);
          if (info > 0xFFFFu) { block[p + x] = static_cast<std::uint8_t>(info >> 16); queue.push_back(static_cast<std::uint32_t>(p + x)); }
        }
        p += kW;
      }
    }
    return;
  }
  for (int ly = 0; ly < 16; ++ly) {
    std::size_t p = at.row(static_cast<std::size_t>(ly) << 4);
    for (int lz = 0; lz < 16; ++lz) {
      const std::size_t i = (static_cast<std::size_t>(ly) << 8) | (static_cast<std::size_t>(lz) << 4);
      for (int x = 0; x < 16; ++x) states[p + x] = static_cast<std::uint16_t>(scratch.stage32[i + x] & 0xFFFFu);
      p += kW;
    }
  }
}

inline std::vector<Light> pack_lighting(std::size_t sections, std::size_t h, const std::uint8_t* sky, const std::uint8_t* block, bool sky_light) {
  const std::uint8_t open = sky_light ? 0xF0u : 0x00u;
  std::array<std::uint8_t, 4096> data{};
  data.fill(open);
  std::vector<Light> out;
  out.reserve(sections);
  for (std::size_t si = 0; si < sections; ++si) {
    if (si * 16 >= h) { out.push_back(Light::make_uniform(open)); continue; }
    for (int ly = 0; ly < 16; ++ly) {
      const std::size_t y = si * 16 + static_cast<std::size_t>(ly);
      if (y >= h) {
        const std::size_t out_row = static_cast<std::size_t>(ly) << 8;
        std::fill(data.begin() + out_row, data.begin() + out_row + 256, open);
        continue;
      }
      const std::size_t y_offset = y * (kW * kW);
      for (int lz = 0; lz < 16; ++lz) {
        const std::size_t p_row = y_offset + (16u + static_cast<std::size_t>(lz)) * kW + 16u;
        const std::size_t out_row = (static_cast<std::size_t>(ly) << 8) | (static_cast<std::size_t>(lz) << 4);
        for (int lx = 0; lx < 16; ++lx) {
          const std::size_t p = p_row + static_cast<std::size_t>(lx);
          data[out_row + lx] = static_cast<std::uint8_t>((sky[p] << 4) | block[p]);
        }
      }
    }
    out.push_back(Light::from_slice(data.data()));
  }
  return out;
}

inline std::vector<Light> light_chunk_with_scratch(
    const std::array<std::array<const Chunk*, 3>, 3>& region,
    const LightTables& tables, bool sky_light, LightScratch& scratch) {
  const Chunk* center = region[1][1];
  const std::size_t sections = center->layout.sections;
  std::size_t top_section = 0;
  for (int dz = 0; dz < 3; ++dz) for (int dx = 0; dx < 3; ++dx) {
    const Chunk* chunk = region[dz][dx];
    if (!chunk) continue;
    for (std::size_t i = chunk->sections.size(); i-- > 0;) {
      if (!chunk->sections[i]->is_uniform(0)) { top_section = std::max(top_section, i + 1); break; }
    }
  }
  const std::size_t h = std::min((top_section + 1) * 16, sections * 16);
  const std::size_t total = kW * kW * h;

  scratch.states.assign(total, 0);
  scratch.sky.assign(total, 0);
  scratch.block.assign(total, 0);
  scratch.clear_queues();

  auto* states = scratch.states.data();
  auto* sky = scratch.sky.data();
  auto* block = scratch.block.data();
  auto& queue = scratch.queue;
  auto& sky_queue = scratch.sky_queue;
  auto& section_scratch = scratch.section;

  for (int dz = 0; dz < 3; ++dz) {
    const std::size_t z_base = static_cast<std::size_t>(dz) * 16;
    for (int dx = 0; dx < 3; ++dx) {
      const Chunk* chunk = region[dz][dx];
      if (!chunk) continue;
      const std::size_t x_base = static_cast<std::size_t>(dx) * 16;
      for (std::size_t si = 0; si < top_section && si < chunk->sections.size(); ++si) {
        const Section& section = *chunk->sections[si];
        if (section.is_uniform(0)) continue;
        At at{x_base, si * 16, z_base};
        states_of(section, tables, at, states, block, queue, section_scratch);
      }
    }
  }

  scratch.present.assign(kW * kW, false);
  for (std::size_t z = 0; z < kW; ++z) for (std::size_t x = 0; x < kW; ++x) scratch.present[z * kW + x] = region[z / 16][x / 16] != nullptr;
  const auto& present = scratch.present;

  scratch.lowest.assign(kW * kW, static_cast<std::int32_t>(h));
  auto& lowest = scratch.lowest;

  for (std::size_t z = 0; z < kW; ++z) {
    for (std::size_t x = 0; x < kW; ++x) {
      const std::size_t col = z * kW + x;
      if (!present[col] || !sky_light) { lowest[col] = static_cast<std::int32_t>(h); continue; }
      std::int32_t y = static_cast<std::int32_t>(h) - 1;
      std::size_t p = (h - 1) * (kW * kW) + col;
      sky[p] = 15;
      while (y > 0) {
        const std::size_t next_p = p - (kW * kW);
        if (tables.packed_edge_occluded(states[p], states[next_p])) break;
        --y; p = next_p; sky[p] = 15;
      }
      lowest[col] = y;
    }
  }

  if (sky_light) {
    for (std::size_t z = 0; z < kW; ++z) {
      for (std::size_t x = 0; x < kW; ++x) {
        const std::size_t col = z * kW + x;
        if (!present[col]) continue;
        const std::int32_t own = lowest[col];
        std::int32_t deepest = own;
        const std::array<std::pair<std::size_t, std::size_t>, 4> nbs = {{{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}}};
        for (auto [nx, nz] : nbs) {
          if (nx < kW && nz < kW && present[nz * kW + nx]) deepest = std::max(deepest, lowest[nz * kW + nx]);
        }
        const std::size_t from = static_cast<std::size_t>(std::max<std::int32_t>(own, 0));
        const std::size_t to = std::min(static_cast<std::size_t>(deepest), h > 0 ? h - 1 : 0);
        if (from <= to) {
          std::size_t p = from * (kW * kW) + col;
          for (std::size_t yy = from; yy <= to; ++yy) { if (sky[p] == 15) sky_queue.push_back(static_cast<std::uint32_t>(p)); p += kW * kW; }
        }
      }
    }
  }

  const auto& block_masks = tables.block_masks();
  const std::size_t types = tables.types();

  auto spread = [&](std::uint8_t* light, std::vector<std::uint32_t>& q) {
    std::size_t head = 0;
    while (head < q.size()) {
      const std::size_t p = q[head++];
      const std::uint8_t level = light[p];
      if (level <= 1) continue;
      const std::uint8_t min_threshold = static_cast<std::uint8_t>(level - 1);
      const std::size_t y = p / (kW * kW);
      const std::size_t col = p % (kW * kW);
      const std::size_t z = col / kW;
      const std::size_t x = col % kW;
      const std::uint16_t from = states[p];
      const std::size_t from_row = static_cast<std::size_t>(from >> 4) * types;
      auto step_neighbour = [&](std::size_t d, std::size_t qidx) {
        if (light[qidx] < min_threshold) {
          const std::uint16_t to = states[qidx];
          const std::uint8_t damp = std::max<std::uint8_t>(static_cast<std::uint8_t>(to & 0xFu), 1);
          if (level > light[qidx] + damp) {
            if ((block_masks[from_row + static_cast<std::size_t>(to >> 4)] & (1u << d)) == 0) {
              light[qidx] = static_cast<std::uint8_t>(level - damp);
              q.push_back(static_cast<std::uint32_t>(qidx));
            }
          }
        }
      };
      if (y > 0) step_neighbour(0, p - kW * kW);
      if (y + 1 < h) step_neighbour(1, p + kW * kW);
      if (z > 0 && present[col - kW]) step_neighbour(2, p - kW);
      if (z + 1 < kW && present[col + kW]) step_neighbour(3, p + kW);
      if (x > 0 && present[col - 1]) step_neighbour(4, p - 1);
      if (x + 1 < kW && present[col + 1]) step_neighbour(5, p + 1);
    }
  };
  spread(sky, sky_queue);
  spread(block, queue);
  auto result = pack_lighting(sections, h, sky, block, sky_light);
  scratch.clear_queues();
  return result;
}

inline std::vector<Light> light_chunk(
    const std::array<std::array<const Chunk*, 3>, 3>& region,
    const LightTables& tables, bool sky_light) {
  LightScratch scratch;
  return light_chunk_with_scratch(region, tables, sky_light, scratch);
}

inline void share_uniform(std::vector<std::shared_ptr<Section>>& sections) {
  std::shared_ptr<Section> uniform[256];
  for (auto& sec : sections) {
    bool u = sec->is_uniform(sec->blocks[0]);
    if (!u) continue;
    // light uniformity: compare all
    bool light_uniform = true;
    const std::uint8_t first = sec->light.get(0);
    for (std::size_t i = 1; i < 4096 && light_uniform; ++i) if (sec->light.get(i) != first) light_uniform = false;
    if (!light_uniform) continue;
    auto key = static_cast<std::uint8_t>(first);
    if (!uniform[key]) { uniform[key] = sec; }
    else if (sec.get() != uniform[key].get()) { sec = uniform[key]; }
  }
}

inline void apply_lighting(Chunk& chunk, std::vector<Light> lights) {
  const std::size_t n = std::min(chunk.sections.size(), lights.size());
  for (std::size_t i = 0; i < n; ++i) {
    if (chunk.sections[i]->light == lights[i]) continue;
    chunk.ensure_unique(i);
    chunk.sections[i]->light = std::move(lights[i]);
  }
  share_uniform(chunk.sections);
}

inline void apply_relighting(Chunk& chunk, std::vector<Light> lights, LightChanges& changed) {
  changed.keyed(chunk.layout.min_y, static_cast<std::int32_t>(chunk.layout.sections));
  const std::size_t n = std::min(chunk.sections.size(), lights.size());
  for (std::size_t sy = 0; sy < n; ++sy) {
    const Light& old = chunk.sections[sy]->light;
    const Light& nl = lights[sy];
    std::uint32_t classes = 0;
    if (old == nl) continue;
    if (old.kind == Light::Kind::Full && nl.kind == Light::Kind::Full) {
      classes = LightChanges::classes_differing(*old.full, *nl.full);
    } else {
      for (std::size_t i = 0; i < 4096; ++i) {
        if (old.get(i) != nl.get(i)) {
          const std::int32_t x = static_cast<std::int32_t>(i & 15);
          const std::int32_t y = static_cast<std::int32_t>(i >> 8);
          const std::int32_t z = static_cast<std::int32_t>((i >> 4) & 15);
          classes |= (1u << LightChanges::class_of(x, y, z));
        }
      }
    }
    if (classes != 0) {
      changed.add(Pos{chunk.x, static_cast<std::int32_t>(sy), chunk.z}, classes);
      chunk.ensure_unique(sy);
      chunk.sections[sy]->light = std::move(lights[sy]);
    }
  }
}

inline void light_from_layers(Chunk& chunk, const std::vector<std::pair<const std::uint8_t*, const std::uint8_t*>>& layers,
                              std::array<std::uint8_t, 256> above, bool sky_light) {
  const std::size_t sections = chunk.layout.sections;
  for (std::size_t si = std::min(sections, layers.size()); si-- > 0;) {
    const auto& [sky_ptr, block_ptr] = layers[si];
    const std::uint8_t* sky = sky_light ? sky_ptr : nullptr;
    const std::uint8_t* block = block_ptr;
    bool all_same = sky == nullptr && block == nullptr;
    if (all_same) {
      for (std::size_t i = 1; i < 256; ++i) if (above[i] != above[0]) { all_same = false; break; }
    }
    if (all_same) {
      chunk.ensure_unique(si);
      chunk.sections[si]->light = Light::make_uniform(static_cast<std::uint8_t>(above[0] << 4));
      continue;
    }
    std::array<std::uint8_t, 4096> data{};
    for (std::size_t i = 0; i < 4096; ++i) {
      const std::uint8_t s = sky ? nibble_at(sky, i) : above[i & 255u];
      const std::uint8_t b = block ? nibble_at(block, i) : 0;
      data[i] = static_cast<std::uint8_t>((s << 4) | b);
    }
    for (std::size_t i = 0; i < 256; ++i) above[i] = static_cast<std::uint8_t>(data[i] >> 4);
    chunk.ensure_unique(si);
    chunk.sections[si]->light = Light::from_slice(data.data());
  }
  share_uniform(chunk.sections);
  chunk.lit = true;
  chunk.light_loaded = true;
}

inline std::vector<std::size_t> update_light_layers(Chunk& chunk,
    const std::vector<std::pair<const std::uint8_t*, const std::uint8_t*>>& layers, bool sky_light) {
  std::vector<std::size_t> changed;
  const std::size_t sections = chunk.layout.sections;
  for (std::size_t si = 0; si < sections && si < layers.size(); ++si) {
    const auto& [sky_ptr, block_ptr] = layers[si];
    const std::uint8_t* sky = sky_light ? sky_ptr : nullptr;
    const std::uint8_t* block = block_ptr;
    if (sky == nullptr && block == nullptr) continue;
    const Light& old = chunk.sections[si]->light;
    std::array<std::uint8_t, 4096> data{};
    bool diff = false;
    for (std::size_t i = 0; i < 4096; ++i) {
      const std::uint8_t was = old.get(i);
      const std::uint8_t s = sky ? nibble_at(sky, i) : static_cast<std::uint8_t>(was >> 4);
      const std::uint8_t b = block ? nibble_at(block, i) : static_cast<std::uint8_t>(was & 0xFu);
      data[i] = static_cast<std::uint8_t>((s << 4) | b);
      diff |= data[i] != was;
    }
    if (!diff) continue;
    chunk.ensure_unique(si);
    chunk.sections[si]->light = Light::from_slice(data.data());
    changed.push_back(si);
  }
  return changed;
}

// ---- incremental relight ----

struct LightWorld {
  virtual ~LightWorld() = default;
  virtual ColumnLayout layout() const = 0;
  virtual std::shared_ptr<Section> section(std::int32_t cx, std::size_t s, std::int32_t cz) = 0;
  virtual void set_section_light(std::int32_t cx, std::size_t s, std::int32_t cz, Light light) = 0;
};

struct ChunkMapWorld : LightWorld {
  struct PairHash { std::size_t operator()(const std::pair<std::int32_t, std::int32_t>& p) const noexcept { return std::hash<std::int64_t>{}((static_cast<std::int64_t>(p.first) << 32) ^ static_cast<std::uint32_t>(p.second)); } };
  std::unordered_map<std::pair<std::int32_t, std::int32_t>, std::shared_ptr<Chunk>, PairHash> chunks;
  ColumnLayout layout() const override {
    for (const auto& kv : chunks) return kv.second->layout;
    return ColumnLayout::vanilla();
  }
  std::shared_ptr<Section> section(std::int32_t cx, std::size_t s, std::int32_t cz) override {
    auto it = chunks.find({cx, cz});
    if (it == chunks.end() || !it->second->lit) return nullptr;
    return it->second->sections[s];
  }
  void set_section_light(std::int32_t cx, std::size_t s, std::int32_t cz, Light light) override {
    auto it = chunks.find({cx, cz});
    if (it == chunks.end()) return;
    auto& ch = it->second;
    ch->ensure_unique(s);
    ch->sections[s]->light = std::move(light);
  }
};

struct RelightScratch {
  std::deque<std::pair<Pos, std::uint8_t>> decrease;
  std::vector<Pos> cleared;
  std::deque<Pos> increase;
  std::unordered_map<std::pair<std::int32_t, std::int32_t>, std::int32_t, ChunkMapWorld::PairHash> sources;
  void clear() { decrease.clear(); cleared.clear(); increase.clear(); sources.clear(); }
};

struct Region {
  LightWorld& world;
  ColumnLayout lay;
  struct Slot { Pos key; std::shared_ptr<Section> section; std::shared_ptr<std::array<std::uint8_t, 4096>> light; };
  std::vector<Slot> slots;
  std::unordered_map<Pos, std::uint32_t, PosHash> index;
  std::pair<Pos, std::uint32_t> last{{INT32_MIN, 0, 0}, UINT32_MAX};

  explicit Region(LightWorld& w) : world(w), lay(w.layout()) { slots.reserve(16); }

  std::optional<std::size_t> slot_of(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto s = lay.section_index(y);
    if (!s) return std::nullopt;
    Pos key{x >> 4, static_cast<std::int32_t>(*s), z >> 4};
    if (last.first != key) last = {key, load(key)};
    if (last.second == UINT32_MAX) return std::nullopt;
    return static_cast<std::size_t>(last.second);
  }
  std::uint32_t load(Pos key) {
    auto it = index.find(key);
    if (it != index.end()) return it->second;
    auto sec = world.section(std::get<0>(key), static_cast<std::size_t>(std::get<1>(key)), std::get<2>(key));
    std::uint32_t slot = UINT32_MAX;
    if (sec) { slots.push_back(Slot{key, sec, nullptr}); slot = static_cast<std::uint32_t>(slots.size() - 1); }
    index[key] = slot;
    return slot;
  }
  std::optional<std::uint32_t> state(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto s = slot_of(x, y, z); if (!s) return std::nullopt;
    return slots[*s].section->get_block(block_index(x, y, z));
  }
  std::optional<std::uint32_t> uniform_state(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto s = slot_of(x, y, z); if (!s) return std::nullopt;
    auto& sec = *slots[*s].section;
    if (!sec.is_uniform(sec.blocks[0])) return std::nullopt;
    return sec.blocks[0];
  }
  std::optional<std::uint8_t> light_at(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto s = slot_of(x, y, z); if (!s) return std::nullopt;
    auto& sl = slots[*s];
    const std::size_t i = block_index(x, y, z);
    if (sl.light) return (*sl.light)[i];
    return sl.section->light_at(i);
  }
  std::optional<std::pair<std::uint32_t, std::uint8_t>> cell(std::int32_t x, std::int32_t y, std::int32_t z) {
    auto s = slot_of(x, y, z); if (!s) return std::nullopt;
    auto& sl = slots[*s];
    const std::size_t i = block_index(x, y, z);
    const std::uint8_t l = sl.light ? (*sl.light)[i] : sl.section->light_at(i);
    return std::pair<std::uint32_t, std::uint8_t>{sl.section->get_block(i), l};
  }
  void update_light(std::int32_t x, std::int32_t y, std::int32_t z, const std::function<std::uint8_t(std::uint8_t)>& f) {
    auto s = slot_of(x, y, z); if (!s) return;
    auto& sl = slots[*s];
    if (!sl.light) {
      sl.light = std::make_shared<std::array<std::uint8_t, 4096>>(sl.section->light.to_array());
    }
    const std::size_t i = block_index(x, y, z);
    (*sl.light)[i] = f((*sl.light)[i]);
  }
  void finish() {
    for (auto& sl : slots) {
      if (!sl.light) continue;
      bool changed = false;
      for (std::size_t i = 0; i < 4096; ++i) if (sl.section->light_at(i) != (*sl.light)[i]) { changed = true; break; }
      if (!changed) continue;
      world.set_section_light(std::get<0>(sl.key), static_cast<std::size_t>(std::get<1>(sl.key)), std::get<2>(sl.key),
                              Light::from_slice(sl.light->data()));
    }
  }
};

inline std::optional<std::uint8_t> level_at(Region& world, bool sky, Pos p) {
  auto l = world.light_at(std::get<0>(p), std::get<1>(p), std::get<2>(p));
  if (!l) return std::nullopt;
  return sky ? static_cast<std::uint8_t>(*l >> 4) : static_cast<std::uint8_t>(*l & 0xFu);
}
inline void set_level(Region& world, bool sky, Pos p, std::uint8_t value) {
  world.update_light(std::get<0>(p), std::get<1>(p), std::get<2>(p), [&](std::uint8_t old) {
    return sky ? static_cast<std::uint8_t>((old & 0x0Fu) | (value << 4)) : static_cast<std::uint8_t>((old & 0xF0u) | (value & 0xFu));
  });
}

inline std::int32_t lowest_sky_source(Region& world, const LightTables& tables, std::int32_t x, std::int32_t z) {
  const std::int32_t min_y = world.lay.min_y;
  const std::int32_t max_y = world.lay.max_y();
  std::int32_t y = max_y - 1;
  auto top = world.state(x, y, z);
  if (!top) return min_y;
  std::uint32_t top_state = *top;
  while (y > min_y) {
    auto u = world.uniform_state(x, y - 1, z);
    if (u && *u == top_state && !tables.edge_occluded(static_cast<std::size_t>(top_state), static_cast<std::size_t>(top_state))) {
      y = ((y - 1 - min_y) & ~15) + min_y;
      continue;
    }
    auto bottom = world.state(x, y - 1, z);
    if (!bottom) break;
    if (tables.edge_occluded(static_cast<std::size_t>(top_state), static_cast<std::size_t>(*bottom))) return y;
    top_state = *bottom;
    --y;
  }
  return min_y;
}

inline void relight_layer(Region& world, const LightTables& tables, bool sky, const std::vector<Pos>& seeds,
                          bool force, RelightScratch& scratch, LightChanges& changed) {
  scratch.decrease.clear(); scratch.cleared.clear(); scratch.increase.clear(); scratch.sources.clear();
  auto& decrease = scratch.decrease; auto& cleared = scratch.cleared; auto& increase = scratch.increase;
  for (const auto& p : seeds) {
    auto old = level_at(world, sky, p);
    if (!old) continue;
    if (!sky && !force && *old > 0) {
      auto st = world.state(std::get<0>(p), std::get<1>(p), std::get<2>(p));
      std::uint8_t emission = st ? tables.cells()[*st].emission : 0;
      if (emission >= *old) {
        if (emission > *old) { set_level(world, sky, p, emission); changed.push(p); }
        decrease.push_back({p, 0});
        increase.push_back(p);
        continue;
      }
    }
    if (*old > 0) { set_level(world, sky, p, 0); changed.push(p); }
    cleared.push_back(p);
    decrease.push_back({p, force ? static_cast<std::uint8_t>(15) : *old});
  }
  while (!decrease.empty()) {
    auto [p, from] = decrease.front(); decrease.pop_front();
    for (const auto& off : kOffsets) {
      Pos q{std::get<0>(p) + off[0], std::get<1>(p) + off[1], std::get<2>(p) + off[2]};
      auto l = level_at(world, sky, q);
      if (!l || *l == 0) continue;
      if (*l < from || (sky && off[1] == -1 && *l == 15 && from == 15)) {
        set_level(world, sky, q, 0); changed.push(q); cleared.push_back(q); decrease.push_back({q, *l});
      } else {
        increase.push_back(q);
      }
    }
  }
  auto& sources = scratch.sources;
  std::pair<std::int32_t, std::int32_t> last_xz{INT32_MIN, INT32_MIN};
  std::int32_t last_lowest = 0;
  for (const auto& p : cleared) {
    std::uint8_t seed = 0;
    if (sky) {
      std::int32_t lowest;
      std::pair<std::int32_t, std::int32_t> xz{std::get<0>(p), std::get<2>(p)};
      if (xz == last_xz) { lowest = last_lowest; }
      else {
        auto it = sources.find(xz);
        if (it == sources.end()) { lowest = lowest_sky_source(world, tables, xz.first, xz.second); sources[xz] = lowest; }
        else lowest = it->second;
        last_xz = xz; last_lowest = lowest;
      }
      seed = std::get<1>(p) >= lowest ? 15 : 0;
    } else {
      auto st = world.state(std::get<0>(p), std::get<1>(p), std::get<2>(p));
      seed = st ? tables.cells()[*st].emission : 0;
    }
    auto cur = level_at(world, sky, p).value_or(15);
    if (seed > cur) { set_level(world, sky, p, seed); changed.push(p); increase.push_back(p); }
  }
  while (!increase.empty()) {
    Pos p = increase.front(); increase.pop_front();
    auto c = world.cell(std::get<0>(p), std::get<1>(p), std::get<2>(p));
    if (!c) continue;
    auto [from, packed] = *c;
    const std::uint8_t l = sky ? static_cast<std::uint8_t>(packed >> 4) : static_cast<std::uint8_t>(packed & 0xFu);
    if (l <= 1) continue;
    for (std::size_t d = 0; d < 6; ++d) {
      const auto& off = kOffsets[d];
      Pos q{std::get<0>(p) + off[0], std::get<1>(p) + off[1], std::get<2>(p) + off[2]};
      auto qc = world.cell(std::get<0>(q), std::get<1>(q), std::get<2>(q));
      if (!qc) continue;
      auto [to, qpacked] = *qc;
      const std::uint8_t ql = sky ? static_cast<std::uint8_t>(qpacked >> 4) : static_cast<std::uint8_t>(qpacked & 0xFu);
      const std::uint8_t next = static_cast<std::uint8_t>(l > tables.cells()[to].dampening ? l - std::max<std::uint8_t>(tables.cells()[to].dampening, 1) : 0);
      if (next > ql && !tables.blocked(static_cast<std::size_t>(from), static_cast<std::size_t>(to), d)) {
        set_level(world, sky, q, next); changed.push(q); increase.push_back(q);
      }
    }
  }
}

inline void relight_region(Region& world, const LightTables& tables, bool sky_light, const std::vector<Pos>& positions,
                           bool force, RelightScratch& scratch, LightChanges& changed) {
  relight_layer(world, tables, false, positions, force, scratch, changed);
  if (sky_light) {
    const std::int32_t min_y = world.lay.min_y;
    const std::int32_t max_y = world.lay.max_y();
    std::vector<Pos> seeds = positions;
    std::unordered_map<std::pair<std::int32_t, std::int32_t>, std::int32_t, ChunkMapWorld::PairHash> columns;
    for (const auto& [x, y_, z] : positions) {
      (void)y_;
      std::pair<std::int32_t, std::int32_t> xz{x, z};
      if (columns.find(xz) != columns.end()) continue;
      const std::int32_t source = lowest_sky_source(world, tables, x, z);
      columns[xz] = source;
      for (std::int32_t y = source; y < max_y; ++y) {
        auto l = level_at(world, true, Pos{x, y, z});
        if (l && *l != 15) seeds.push_back(Pos{x, y, z});
      }
      std::int32_t y = source - 1;
      while (y >= min_y && level_at(world, true, Pos{x, y, z}) == std::optional<std::uint8_t>(15)) {
        seeds.push_back(Pos{x, y, z});
        --y;
      }
    }
    relight_layer(world, tables, true, seeds, force, scratch, changed);
  }
}

inline void relight(LightWorld& world, const LightTables& tables, bool sky_light, const std::vector<Pos>& positions,
                    bool force, LightChanges& changed) {
  changed.keyed(world.layout().min_y, static_cast<std::int32_t>(world.layout().sections));
  if (positions.empty()) return;
  RelightScratch scratch;
  Region region(world);
  relight_region(region, tables, sky_light, positions, force, scratch, changed);
  region.finish();
}

} // namespace facile::world::light