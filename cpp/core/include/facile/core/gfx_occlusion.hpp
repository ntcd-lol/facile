#pragma once

// Deterministic CPU section occlusion graph, ported from
// crates/horizon-client-render/src/gfx/occlusion.rs.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace facile::core::gfx_occlusion {

struct SectionKey {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t z = 0;

  bool operator==(const SectionKey&) const = default;
};

struct ColumnKey {
  std::int32_t x = 0;
  std::int32_t z = 0;
  bool operator==(const ColumnKey&) const = default;
};

struct ColumnKeyHash {
  std::size_t operator()(const ColumnKey& k) const noexcept {
    std::size_t h = std::hash<std::int32_t>{}(k.x);
    h ^= std::hash<std::int32_t>{}(k.z) + 0x9e3779b97f4a7c15ULL + (h << 6U) + (h >> 2U);
    return h;
  }
};

using ColumnSet = std::unordered_set<ColumnKey, ColumnKeyHash>;

struct DVec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

inline constexpr std::array<std::array<std::int32_t, 3>, 6> kSteps = {{
    {{0, -1, 0}},
    {{0, 1, 0}},
    {{0, 0, -1}},
    {{0, 0, 1}},
    {{-1, 0, 0}},
    {{1, 0, 0}},
}};

inline constexpr std::uint8_t kReached = 1u << 7;
inline constexpr std::int32_t kDistantSections = 60 >> 4;
inline constexpr double kDistantSqr = 3600.0;
inline constexpr double kSectionDiagonal = 28.0;
inline constexpr std::uint8_t kSees = 0xFFu;
inline constexpr std::size_t kEditCap = 1u << 16;
inline constexpr std::uint64_t kAllVisible = 0xFFFF'FFFF'FFFF'FFFFULL;

inline std::int32_t floor_i32(double x) {
  const std::int32_t i = static_cast<std::int32_t>(x);
  return i - static_cast<std::int32_t>(static_cast<double>(i) > x);
}

struct Edit {
  enum class Kind : std::uint8_t { Set, Clear };
  Kind kind = Kind::Clear;
  SectionKey key{};
  std::uint64_t vis = kAllVisible;
};

class Columns {
 public:
  Columns(std::int32_t min_y, std::int32_t sections) : min_y_(min_y), sections_(sections) {}

  SectionKey section_of(DVec3 pos) const {
    return {
        floor_i32(pos.x) >> 4,
        (floor_i32(pos.y) - min_y_) >> 4,
        floor_i32(pos.z) >> 4,
    };
  }

  bool set(SectionKey key, std::uint64_t vis) {
    if (key.y < 0 || key.y >= sections_) return false;
    ColumnKey ck{key.x, key.z};
    auto it = map_.find(ck);
    if (it == map_.end()) {
      if (vis == kAllVisible) return false;
      auto col = std::vector<std::uint64_t>(static_cast<std::size_t>(sections_), kAllVisible);
      it = map_.emplace(ck, std::move(col)).first;
    }
    auto& slot = it->second[static_cast<std::size_t>(key.y)];
    if (slot == vis) return false;
    slot = vis;
    if (vis == kAllVisible) {
      bool all = true;
      for (std::int32_t i = 0; i < sections_; ++i) {
        if (it->second[static_cast<std::size_t>(i)] != kAllVisible) {
          all = false;
          break;
        }
      }
      if (all) map_.erase(it);
    }
    return true;
  }

  std::uint64_t get(SectionKey key) const {
    auto it = map_.find(ColumnKey{key.x, key.z});
    if (it == map_.end()) return kAllVisible;
    if (key.y < 0 || key.y >= sections_) return kAllVisible;
    return it->second[static_cast<std::size_t>(key.y)];
  }

  void apply(const Edit& edit) {
    if (edit.kind == Edit::Kind::Clear) {
      map_.clear();
    } else {
      set(edit.key, edit.vis);
    }
  }

  void clear() { map_.clear(); }

  std::int32_t min_y() const { return min_y_; }
  std::int32_t sections() const { return sections_; }

  const std::unordered_map<ColumnKey, std::vector<std::uint64_t>, ColumnKeyHash>& map() const {
    return map_;
  }
  std::unordered_map<ColumnKey, std::vector<std::uint64_t>, ColumnKeyHash>& map_mut() { return map_; }

 private:
  std::int32_t min_y_ = 0;
  std::int32_t sections_ = 0;
  std::unordered_map<ColumnKey, std::vector<std::uint64_t>, ColumnKeyHash> map_;
};

struct Graph {
  SectionKey from{};
  std::int32_t radius = 0;
  std::int32_t min_y = 0;
  std::int32_t sections = 0;
  std::int32_t y0 = 0;
  std::int32_t height = 0;
  std::vector<std::uint8_t> directions;
  std::vector<std::uint8_t> entered;
  std::vector<std::uint32_t> bits;
  bool sky_reached = false;
  std::vector<std::uint8_t> rays;

  std::optional<std::size_t> index(SectionKey key) const {
    const std::int32_t dx = key.x - from.x;
    const std::int32_t dz = key.z - from.z;
    const std::int32_t dy = key.y - y0;
    const std::int32_t side = 2 * radius + 1;
    if (std::abs(dx) > radius || std::abs(dz) > radius || dy < 0 || dy >= height) return std::nullopt;
    return static_cast<std::size_t>(((dz + radius) * side + dx + radius) * height + dy);
  }

  SectionKey key_at(std::size_t index_value) const {
    const std::int32_t side = 2 * radius + 1;
    const std::int32_t i = static_cast<std::int32_t>(index_value);
    const std::int32_t column = i / height;
    return {
        from.x + column % side - radius,
        y0 + i % height,
        from.z + column / side - radius,
    };
  }

  bool contains(SectionKey key) const {
    if (auto i = index(key)) {
      return (directions[*i] & kReached) != 0;
    }
    if (key.y >= 0 && key.y <= sections && key.y >= y0 + height &&
        std::abs(key.x - from.x) <= radius && std::abs(key.z - from.z) <= radius) {
      return sky_reached;
    }
    return false;
  }

  void set_reached(std::size_t i, std::uint8_t dirs) {
    directions[i] = dirs;
    bits[i / 32] |= 1u << (i % 32u);
  }

  void seed_outside(DVec3 camera, std::deque<std::uint32_t>& queue) {
    std::int32_t y = 0;
    std::int32_t travel = 0;
    if (from.y < 0) {
      y = 0;
      travel = 1;
    } else {
      y = sections - 1;
      travel = 0;
    }
    const std::int64_t bx = static_cast<std::int64_t>(std::floor(camera.x));
    const std::int64_t bz = static_cast<std::int64_t>(std::floor(camera.z));
    struct Seed {
      std::int64_t dist2;
      std::int32_t dx;
      std::int32_t dz;
      std::uint8_t directions;
    };
    std::vector<Seed> seeds;
    seeds.reserve(static_cast<std::size_t>((2 * radius + 1) * (2 * radius + 1)));
    for (std::int32_t dx = -radius; dx <= radius; ++dx) {
      for (std::int32_t dz = -radius; dz <= radius; ++dz) {
        std::uint8_t dirs = static_cast<std::uint8_t>(kReached | (1u << travel));
        if (dx > 0) dirs |= 1u << 5;
        else if (dx < 0) dirs |= 1u << 4;
        if (dz > 0) dirs |= 1u << 3;
        else if (dz < 0) dirs |= 1u << 2;
        auto centre = [](std::int32_t section) -> std::int64_t {
          return static_cast<std::int64_t>(section) * 16 + 8;
        };
        const std::int64_t ox = bx - centre(from.x + dx);
        const std::int64_t oz = bz - centre(from.z + dz);
        seeds.push_back({ox * ox + oz * oz, dx, dz, dirs});
      }
    }
    std::sort(seeds.begin(), seeds.end(), [](const Seed& a, const Seed& b) {
      if (a.dist2 != b.dist2) return a.dist2 < b.dist2;
      if (a.dx != b.dx) return a.dx < b.dx;
      if (a.dz != b.dz) return a.dz < b.dz;
      return a.directions < b.directions;
    });
    for (const auto& s : seeds) {
      const auto i = index({from.x + s.dx, y, from.z + s.dz});
      if (!i) continue;
      set_reached(*i, s.directions);
      entered[*i] = static_cast<std::uint8_t>(1u << (travel ^ 1));
      queue.push_back(static_cast<std::uint32_t>(*i));
    }
  }

  std::optional<std::uint8_t> walk(SectionKey corner, DVec3 camera, std::uint8_t known) const {
    std::array<double, 3> check = {
        static_cast<double>(corner.x * 16),
        static_cast<double>(corner.y * 16 + min_y),
        static_cast<double>(corner.z * 16),
    };
    const std::array<double, 3> cam = {camera.x, camera.y, camera.z};
    const std::array<double, 3> to = {cam[0] - check[0], cam[1] - check[1], cam[2] - check[2]};
    const double inv = 1.0 / std::sqrt(to[0] * to[0] + (to[1] * to[1] + to[2] * to[2]));
    const std::array<double, 3> step = {to[0] * inv * kSectionDiagonal, to[1] * inv * kSectionDiagonal,
                                        to[2] * inv * kSectionDiagonal};
    const double min_yf = static_cast<double>(min_y);
    const double max_yf = static_cast<double>(min_y + sections * 16 - 1);
    auto far = [&](const std::array<double, 3>& p) -> bool {
      const double x = p[0] - cam[0];
      const double y = p[1] - cam[1];
      const double z = p[2] - cam[2];
      return x * x + (y * y + z * z) > kDistantSqr;
    };
    std::uint8_t sample = 0;
    while (static_cast<unsigned>(sample) + 1u < static_cast<unsigned>(known)) {
      for (int c = 0; c < 3; ++c) check[c] += step[c];
      ++sample;
    }
    while (far(check)) {
      for (int c = 0; c < 3; ++c) check[c] += step[c];
      sample = static_cast<std::uint8_t>(sample == 0xFFu ? 0xFFu : sample + 1u);
      if (check[1] > max_yf || check[1] < min_yf) break;
      const SectionKey section = {
          floor_i32(check[0]) >> 4,
          (floor_i32(check[1]) - min_y) >> 4,
          floor_i32(check[2]) >> 4,
      };
      if (!contains(section)) {
        return sample == kSees ? std::optional<std::uint8_t>{std::uint8_t{0}} : std::optional<std::uint8_t>{sample};
      }
    }
    return std::nullopt;
  }

  bool sees_camera(SectionKey key, int d, const std::array<std::int32_t, 3>& centre, DVec3 camera, bool full) {
    const std::array<std::int32_t, 3> origin = {key.x * 16, key.y * 16 + min_y, key.z * 16};
    const int axis = d / 2 == 0 ? 1 : (d / 2 == 1 ? 2 : 0);
    auto far_corner = [&](int c) -> std::int32_t {
      if (c == axis) return static_cast<std::int32_t>(centre[c] > origin[c]);
      return static_cast<std::int32_t>(centre[c] < origin[c]);
    };
    const SectionKey corner = {key.x + far_corner(0), key.y + far_corner(1), key.z + far_corner(2)};
    std::optional<std::size_t> slot;
    if (full) {
      const std::int32_t side = 2 * radius + 2;
      const std::int32_t x = corner.x - from.x + radius;
      const std::int32_t z = corner.z - from.z + radius;
      slot = static_cast<std::size_t>(((z * side + x) * (height + 1) + corner.y - y0));
    }
    const std::uint8_t known = slot ? rays[*slot] : 0u;
    if (known == kSees) return true;
    const auto failed = walk(corner, camera, known);
    if (slot) rays[*slot] = failed ? *failed : kSees;
    return !failed.has_value();
  }

  template <typename VisFn>
  bool propagate(std::deque<std::uint32_t>& queue, DVec3 camera, bool full, VisFn&& vis_fn) {
    bool grew = false;
    const std::int32_t eye_x = floor_i32(camera.x) >> 4;
    const std::int32_t eye_y = (floor_i32(camera.y) - min_y) >> 4;
    const std::int32_t eye_z = floor_i32(camera.z) >> 4;
    const std::array<std::int32_t, 3> centre = {eye_x * 16 + 8, eye_y * 16 + min_y + 8, eye_z * 16 + 8};
    while (!queue.empty()) {
      const std::size_t i = queue.front();
      queue.pop_front();
      const SectionKey key = key_at(i);
      if (key.y == y0 + height - 1) sky_reached = true;
      const std::uint8_t dirs = directions[i];
      const std::uint8_t ent = entered[i];
      std::uint8_t exits = 0;
      if (ent == 0) {
        exits = 0x3Fu;
      } else {
        const std::uint64_t vis = vis_fn(i, key);
        for (int face = 0; face < 6; ++face) {
          if ((ent & (1u << face)) != 0) {
            exits |= static_cast<std::uint8_t>((vis >> (face * 6)) & 0x3Fu);
          }
        }
      }
      const bool distant = std::abs(key.x - eye_x) > kDistantSections ||
                           std::abs(key.y - eye_y) > kDistantSections ||
                           std::abs(key.z - eye_z) > kDistantSections;
      const bool reuse = eye_x == from.x && eye_y == from.y && eye_z == from.z;
      std::array<std::optional<bool>, 3> seen{};
      for (int d = 0; d < 6; ++d) {
        if ((exits & (1u << d)) == 0 || (dirs & (1u << (d ^ 1))) != 0) continue;
        const auto& step = kSteps[static_cast<std::size_t>(d)];
        const SectionKey next = {key.x + step[0], key.y + step[1], key.z + step[2]};
        if (next.y < -1 || next.y > sections) continue;
        const auto ni = index(next);
        if (!ni) continue;
        if (distant) {
          const int axis = d / 2;
          bool sees = false;
          if (seen[static_cast<std::size_t>(axis)].has_value() && reuse) {
            sees = *seen[static_cast<std::size_t>(axis)];
          } else {
            sees = sees_camera(key, d, centre, camera, full);
          }
          seen[static_cast<std::size_t>(axis)] = sees;
          if (!sees) continue;
        }
        if ((directions[*ni] & kReached) == 0) {
          set_reached(*ni, static_cast<std::uint8_t>(dirs | (1u << d)));
          entered[*ni] = static_cast<std::uint8_t>(1u << (d ^ 1));
          queue.push_back(static_cast<std::uint32_t>(*ni));
          grew = true;
        } else {
          entered[*ni] |= static_cast<std::uint8_t>(1u << (d ^ 1));
        }
      }
    }
    return grew;
  }

  void search(const Columns& columns, DVec3 camera, std::int32_t radius_in, std::vector<std::uint64_t>& vis,
              std::deque<std::uint32_t>& queue) {
    const SectionKey start_from = columns.section_of(camera);
    from = start_from;
    radius = radius_in;
    min_y = columns.min_y();
    sections = columns.sections();
    y0 = -1;
    if (from.y >= sections) {
      height = sections + 2;
    } else {
      std::int32_t max_non_air_y = 0;
      for (std::int32_t dz = -radius; dz <= radius; ++dz) {
        for (std::int32_t dx = -radius; dx <= radius; ++dx) {
          auto it = columns.map().find(ColumnKey{from.x + dx, from.z + dz});
          if (it == columns.map().end()) continue;
          const auto& column = it->second;
          for (std::int32_t y = static_cast<std::int32_t>(column.size()) - 1; y >= 0; --y) {
            if (y <= max_non_air_y) break;
            if (column[static_cast<std::size_t>(y)] != kAllVisible) {
              max_non_air_y = y;
              break;
            }
          }
        }
      }
      const std::int32_t top_y = std::max(max_non_air_y, from.y);
      height = std::min(std::max(top_y + 3, 3), sections + 2);
    }
    const std::size_t side = static_cast<std::size_t>(2 * radius + 1);
    const std::size_t size = side * side * static_cast<std::size_t>(height);
    directions.assign(size, 0u);
    bits.assign((size + 31u) / 32u, 0u);
    entered.assign(size, 0u);
    sky_reached = false;
    rays.assign((side + 1u) * (side + 1u) * static_cast<std::size_t>(height + 1), 0u);
    vis.assign(size, kAllVisible);
    for (std::int32_t dz = -radius; dz <= radius; ++dz) {
      for (std::int32_t dx = -radius; dx <= radius; ++dx) {
        auto it = columns.map().find(ColumnKey{from.x + dx, from.z + dz});
        if (it == columns.map().end()) continue;
        const auto base = index({from.x + dx, 0, from.z + dz});
        if (!base) continue;
        const auto& column = it->second;
        const std::size_t len = static_cast<std::size_t>(std::min<std::int32_t>(static_cast<std::int32_t>(column.size()), height - 1));
        std::copy_n(column.begin(), len, vis.begin() + static_cast<std::ptrdiff_t>(*base));
      }
    }
    queue.clear();
    if (from.y >= 0 && from.y < sections) {
      const auto start = index(from);
      if (start) {
        set_reached(*start, kReached);
        queue.push_back(static_cast<std::uint32_t>(*start));
      }
    } else {
      seed_outside(camera, queue);
    }
    propagate(queue, camera, true, [&](std::size_t i, SectionKey) { return vis[i]; });
  }
};

struct Reach {
  std::uint64_t generation = 0;
  std::int32_t from_x = 0;
  std::int32_t from_z = 0;
  std::int32_t radius = 0;
  std::int32_t y0 = 0;
  std::int32_t height = 0;
  std::int32_t sections = 0;
  bool sky_reached = false;
  const std::uint32_t* bits = nullptr;
  std::size_t bits_len = 0;

  bool contains(SectionKey key) const {
    const std::int32_t r = radius;
    const std::int32_t dx = key.x - from_x;
    const std::int32_t dz = key.z - from_z;
    const std::int32_t dy = key.y - y0;
    if (dx < -r || dx > r || dz < -r || dz > r || dy < 0) return false;
    if (dy >= height) {
      return sky_reached && key.y >= 0 && key.y <= sections;
    }
    const std::size_t i = static_cast<std::size_t>(((dz + r) * (2 * r + 1) + dx + r) * height + dy);
    const std::size_t word = i / 32u;
    if (word >= bits_len) return false;
    return ((bits[word] >> (i % 32u)) & 1u) != 0u;
  }
};

inline std::uint64_t next_generation() {
  static std::atomic<std::uint64_t> next{1};
  return next.fetch_add(1, std::memory_order_relaxed);
}

class Occlusion {
 public:
  explicit Occlusion(std::int32_t min_y, std::int32_t sections) : columns_(min_y, sections) {
    generation_ = next_generation();
  }

  std::uint64_t generation() const { return generation_; }

  void set(SectionKey key, std::uint64_t vis) {
    if (columns_.set(key, vis)) changed(key, vis);
  }

  void remove_column(std::int32_t x, std::int32_t z) {
    auto it = columns_.map_mut().find(ColumnKey{x, z});
    if (it == columns_.map_mut().end()) return;
    auto column = std::move(it->second);
    columns_.map_mut().erase(it);
    for (std::size_t y = 0; y < column.size(); ++y) {
      if (column[y] != kAllVisible) {
        changed({x, static_cast<std::int32_t>(y), z}, kAllVisible);
      }
    }
  }

  void remove_columns(const ColumnSet& gone) {
    bool all_gone = true;
    for (const auto& kv : columns_.map()) {
      if (gone.find(kv.first) == gone.end()) {
        all_gone = false;
        break;
      }
    }
    if (all_gone) {
      clear();
      return;
    }
    for (const auto& g : gone) {
      remove_column(g.x, g.z);
    }
  }

  void clear() {
    columns_.clear();
    edits_.clear();
    edits_.push_back(Edit{Edit::Kind::Clear, {}, kAllVisible});
    resync_ = false;
    dirty_ = true;
    if (graph_) {
      spare_ = std::move(*graph_);
      graph_.reset();
      generation_ = next_generation();
    }
    searched_.reset();
    discard_ = running_.has_value();
    changed_.clear();
    changed_late_.clear();
  }

  bool contains(SectionKey key) const {
    if (!graph_) return true;
    return graph_->contains(key);
  }

  std::optional<bool> visible_for_camera(SectionKey key, SectionKey camera_section) const {
    if (!graph_) return std::nullopt;
    if (!(graph_->from == camera_section)) return std::nullopt;
    const std::int64_t dx = static_cast<std::int64_t>(key.x) - static_cast<std::int64_t>(graph_->from.x);
    const std::int64_t dz = static_cast<std::int64_t>(key.z) - static_cast<std::int64_t>(graph_->from.z);
    if (std::llabs(dx) > static_cast<long long>(graph_->radius) ||
        std::llabs(dz) > static_cast<long long>(graph_->radius) ||
        key.y < graph_->y0 || key.y > graph_->sections) {
      return std::nullopt;
    }
    return graph_->contains(key);
  }

  std::optional<Reach> reach() const {
    if (!graph_) return std::nullopt;
    return Reach{generation_, graph_->from.x, graph_->from.z, graph_->radius,    graph_->y0,
                 graph_->height,    graph_->sections, graph_->sky_reached, graph_->bits.data(), graph_->bits.size()};
  }

  bool reach_is_exact() const {
    if (!graph_) return true;
    const auto& g = *graph_;
    if (g.bits.size() != (g.directions.size() + 31u) / 32u) return false;
    for (std::size_t i = 0; i < g.directions.size(); ++i) {
      const bool bit = ((g.bits[i / 32u] >> (i % 32u)) & 1u) != 0u;
      const bool reached = (g.directions[i] & kReached) != 0;
      if (bit != reached) return false;
    }
    return true;
  }

  void update(DVec3 camera, std::int32_t radius) {
    const SectionKey from = columns_.section_of(camera);
    collect(false);
    propagate_changes(camera);
    if (!running_.has_value() && (dirty_ || !searched_.has_value() || !(*searched_ == Searched{from, radius}))) {
      start(camera, radius);
    }
    if (graph_ && !(graph_->from == from) && !graph_->contains(from)) {
      spare_ = std::move(*graph_);
      graph_.reset();
      generation_ = next_generation();
    }
  }

  // Test helper: wait for running search and apply changes.
  void settle(DVec3 camera, std::int32_t radius) {
    update(camera, radius);
    collect(true);
    propagate_changes(camera);
  }

  // Internal state exposed for parity tests.
  struct Searched {
    SectionKey from{};
    std::int32_t radius = 0;
    bool operator==(const Searched&) const = default;
  };

  void changed(SectionKey key, std::uint64_t vis) {
    dirty_ = true;
    if (edits_.size() >= kEditCap || changed_.size() >= kEditCap) {
      resync_ = true;
      edits_.clear();
      changed_.clear();
      changed_late_.clear();
    }
    if (resync_) return;
    edits_.push_back(Edit{Edit::Kind::Set, key, vis});
    changed_.push_back(key);
    if (running_.has_value()) changed_late_.push_back(key);
  }

  void resync_edits() {
    resync_ = false;
    edits_.clear();
    edits_.push_back(Edit{Edit::Kind::Clear, {}, kAllVisible});
    for (const auto& kv : columns_.map()) {
      const auto& ck = kv.first;
      const auto& column = kv.second;
      for (std::size_t y = 0; y < column.size(); ++y) {
        if (column[y] != kAllVisible) {
          edits_.push_back(Edit{Edit::Kind::Set, {ck.x, static_cast<std::int32_t>(y), ck.z}, column[y]});
        }
      }
    }
  }

  void start(DVec3 camera, std::int32_t radius) {
    const SectionKey from = columns_.section_of(camera);
    dirty_ = false;
    searched_ = Searched{from, radius};
    if (resync_) resync_edits();
    Graph g = std::move(spare_);
    spare_ = Graph{};
    for (const auto& e : edits_) columns_.apply(e);
    edits_.clear();
    g.search(columns_, camera, radius, vis_, queue_);
    running_.reset();
    discard_ = false;
    land(std::move(g));
    changed_.clear();
    changed_late_.clear();
  }

  void collect(bool /*wait*/) {}

  void land(Graph g) {
    if (graph_) spare_ = std::move(*graph_);
    graph_ = std::move(g);
    generation_ = next_generation();
  }

  void propagate_changes(DVec3 camera) {
    if (!graph_) {
      changed_.clear();
      return;
    }
    queue_.clear();
    for (const auto& key : changed_) {
      auto i = graph_->index(key);
      if (i && (graph_->directions[*i] & kReached) != 0) {
        queue_.push_back(static_cast<std::uint32_t>(*i));
      }
    }
    changed_.clear();
    if (graph_->propagate(queue_, camera, false, [&](std::size_t, SectionKey k) { return columns_.get(k); })) {
      generation_ = next_generation();
    }
  }

  const Columns& columns() const { return columns_; }
  Columns& columns_mut() { return columns_; }
  const std::optional<Graph>& graph() const { return graph_; }
  const std::vector<Edit>& edits() const { return edits_; }
  const std::vector<SectionKey>& changed() const { return changed_; }
  bool running() const { return running_.has_value(); }

  Columns columns_;
  std::vector<Edit> edits_;
  bool dirty_ = true;
  std::optional<Graph> graph_;
  Graph spare_{};
  std::optional<Searched> running_;
  bool discard_ = false;
  std::optional<Searched> searched_;
  std::vector<SectionKey> changed_;
  std::vector<SectionKey> changed_late_;
  std::vector<std::uint64_t> vis_;
  std::deque<std::uint32_t> queue_;
  std::uint64_t generation_ = 0;
  bool resync_ = false;
};

}  // namespace facile::core::gfx_occlusion
