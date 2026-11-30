#pragma once

#include "facile/renderer/mesher/vertex.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace facile::renderer::mesher {

// A mesh's solid quads sorted by the side they face, so that the renderer
// can leave out the quads turned away from the eye before the GPU shades
// their vertices.
//
// Port of crates/horizon-client-render/src/mesher/sides.rs.

// The buckets in mesh order: +X, +Z, other, +Y, -Z, -X, -Y.
struct Bucket {
  enum class Kind : std::uint8_t { Side, Other };
  Kind kind = Kind::Other;
  std::size_t axis = 0;
  bool positive = true;
};

inline constexpr std::array<Bucket, 7> BUCKETS{{
    {Bucket::Kind::Side, 0, true},
    {Bucket::Kind::Side, 2, true},
    {Bucket::Kind::Other, 0, true},
    {Bucket::Kind::Side, 1, true},
    {Bucket::Kind::Side, 2, false},
    {Bucket::Kind::Side, 0, false},
    {Bucket::Kind::Side, 1, false},
}};
inline constexpr std::size_t OTHER_BUCKET = 2;
// How far, in blocks, the eye must be behind a bucket's planes before the
// bucket is left out.
inline constexpr float MARGIN = 1.0F / 16.0F;

// Whether meshes sorted from now on put every bucket's opaque quads before
// any cutout ones: set by the renderer when it draws them in two passes.
inline std::atomic<bool>& grouped_flag() {
  static std::atomic<bool> flag{false};
  return flag;
}

inline void group_parts(bool on) { grouped_flag().store(on, std::memory_order_relaxed); }

// The bucket and whether it holds cutout quads of the nth part of a mesh.
[[nodiscard]] inline std::pair<std::size_t, bool> slot(bool grouped, std::size_t n) {
  if (grouped) {
    return {n % 7, n >= 7};
  }
  return {n / 2, n % 2 == 1};
}

enum class Part : std::uint8_t { All, Opaque, Cutout };

struct Sides {
  // The solid quads up to the end of each part of each bucket, in mesh order.
  std::array<std::uint32_t, 14> ends{};
  // Whether all the opaque parts come first (group_parts).
  bool grouped = false;
  // Whether opaque and cutout quads are apart; else either part is every quad.
  bool split = false;
  // Per bucket facing a positive direction, its lowest plane; facing a
  // negative one, its highest (unused for the other bucket).
  std::array<float, 7> planes{};

  Sides() = default;

  [[nodiscard]] static Sides unsorted(std::uint32_t quads) {
    Sides s;
    for (std::size_t i = OTHER_BUCKET * 2; i < s.ends.size(); ++i) {
      s.ends[i] = quads;
    }
    s.grouped = false;
    s.split = false;
    s.planes.fill(0.0F);
    return s;
  }

  [[nodiscard]] static Sides from_parts(std::array<std::uint32_t, 14> ends_, bool grouped_,
                                        bool split_, std::array<float, 7> planes_) {
    Sides s;
    s.ends = ends_;
    s.grouped = grouped_;
    s.split = split_;
    s.planes = planes_;
    return s;
  }

  [[nodiscard]] std::uint32_t quads() const { return ends[13]; }

  template <typename Draw>
  void visible(std::array<float, 3> eye, Draw&& draw) const {
    visible_from(eye, eye[1], Part::All, std::forward<Draw>(draw));
  }

  template <typename Draw>
  void visible_from(std::array<float, 3> eye, float low, Part part, Draw&& draw) const {
    const auto seen = [&](std::size_t i) -> bool {
      const Bucket& b = BUCKETS[i];
      if (b.kind == Bucket::Kind::Side && b.positive) {
        return eye[b.axis] > planes[i] - MARGIN;
      }
      if (b.kind == Bucket::Kind::Side && !b.positive && b.axis == 1) {
        return low < planes[i] + MARGIN;
      }
      if (b.kind == Bucket::Kind::Side && !b.positive) {
        return eye[b.axis] < planes[i] + MARGIN;
      }
      return true; // Other
    };
    runs(seen, part, std::forward<Draw>(draw));
  }

  [[nodiscard]] std::optional<std::pair<std::array<std::uint32_t, 7>, std::array<float, 7>>>
  thresholds() const {
    if (grouped) {
      return std::nullopt;
    }
    std::array<float, 7> t{};
    for (std::size_t i = 0; i < 7; ++i) {
      const Bucket& b = BUCKETS[i];
      if (b.kind == Bucket::Kind::Side && b.positive) {
        t[i] = planes[i] - MARGIN;
      } else if (b.kind == Bucket::Kind::Side && !b.positive) {
        t[i] = planes[i] + MARGIN;
      } else {
        t[i] = 0.0F;
      }
    }
    std::array<std::uint32_t, 7> e{};
    for (std::size_t b = 0; b < 7; ++b) {
      e[b] = ends[b * 2 + 1];
    }
    return std::make_pair(e, t);
  }

  template <typename Draw>
  void every(Part part, Draw&& draw) const {
    runs([](std::size_t) { return true; }, part, std::forward<Draw>(draw));
  }

  template <typename Seen, typename Draw>
  void runs(Seen&& seen, Part part, Draw&& draw) const {
    std::uint32_t start = 0;
    std::optional<std::uint32_t> run;
    for (std::size_t n = 0; n < ends.size(); ++n) {
      const std::uint32_t end = ends[n];
      if (end == start) {
        continue;
      }
      const auto [bucket, cutout] = slot(grouped, n);
      bool wanted = true;
      if (part == Part::All) {
        wanted = true;
      } else if (!split) {
        wanted = true;
      } else if (part == Part::Opaque) {
        wanted = !cutout;
      } else { // Cutout
        wanted = cutout;
      }
      const bool is_seen = wanted && seen(bucket);
      if (is_seen && !run.has_value()) {
        run = start;
      } else if (!is_seen && run.has_value()) {
        draw(*run, start - *run);
        run.reset();
      }
      start = end;
    }
    if (run.has_value()) {
      draw(*run, start - *run);
    }
  }

  [[nodiscard]] bool operator==(const Sides& o) const = default;
};

// The bucket of a quad: the axis plane it lies in and the side its
// triangles (corners 0,1,2 and 0,2,3) face.
[[nodiscard]] inline std::size_t bucket_of(const std::array<TerrainVertex, 4>& quad) {
  std::array<std::array<float, 3>, 4> p{};
  for (std::size_t i = 0; i < 4; ++i) p[i] = quad[i].pos;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    bool same = true;
    for (std::size_t i = 1; i < 4; ++i) {
      if (p[i][axis] != p[0][axis]) {
        same = false;
        break;
      }
    }
    if (!same) continue;
    const std::size_t u = (axis + 1) % 3;
    const std::size_t w = (axis + 2) % 3;
    const auto area = [&](std::size_t a, std::size_t b, std::size_t c) -> float {
      return (p[b][u] - p[a][u]) * (p[c][w] - p[a][w]) -
             (p[b][w] - p[a][w]) * (p[c][u] - p[a][u]);
    };
    const float first = area(0, 1, 2);
    const float second = area(0, 2, 3);
    const bool positive = first >= 0.0F && second >= 0.0F;
    const bool negative = first <= 0.0F && second <= 0.0F;
    if (positive == negative) {
      return OTHER_BUCKET;
    }
    for (std::size_t bi = 0; bi < BUCKETS.size(); ++bi) {
      const Bucket& b = BUCKETS[bi];
      if (b.kind == Bucket::Kind::Side && b.axis == axis && b.positive == positive) {
        return bi;
      }
    }
    assert(false && "every side has a bucket");
    return OTHER_BUCKET;
  }
  return OTHER_BUCKET;
}

struct SortScratch {
  std::vector<std::uint8_t> slots;
  std::vector<std::uint64_t> keys;
  std::vector<std::array<TerrainVertex, 4>> sorted;
  std::vector<std::uint32_t> tints;
  std::vector<TerrainSource> sources;
};

inline SortScratch& sort_scratch() {
  thread_local SortScratch s;
  return s;
}

// f32::total_cmp's order as an unsigned integer's.
[[nodiscard]] inline std::uint32_t total_order_key(float v) {
  static_assert(sizeof(float) == sizeof(std::uint32_t));
  std::uint32_t b = 0;
  std::memcpy(&b, &v, 4);
  const std::int32_t i = static_cast<std::int32_t>(b);
  const std::uint32_t mask = static_cast<std::uint32_t>(i >> 31) >> 1;
  const std::int32_t xored = static_cast<std::int32_t>(b ^ mask);
  return static_cast<std::uint32_t>(xored) ^ 0x8000'0000u;
}

inline Sides sort_with(std::vector<TerrainVertex>& solid, std::vector<std::uint32_t>& tints,
                       std::vector<TerrainSource>& sources, bool grouped, SortScratch& scratch) {
  assert(solid.size() % 4 == 0 && "solid vertices come in quads");
  const std::size_t quads_len = solid.size() / 4;
  auto quad_at = [&](std::size_t qi) -> const std::array<TerrainVertex, 4>& {
    return *reinterpret_cast<const std::array<TerrainVertex, 4>*>(&solid[qi * 4]);
  };
  const auto is_cutout = [&](std::size_t qi) -> bool {
    return (solid[qi * 4].layer & OPAQUE_LAYER) == 0;
  };
  const auto position = [&](std::size_t b, bool cutout) -> std::size_t {
    if (grouped) {
      return b + 7 * static_cast<std::size_t>(cutout);
    }
    return b * 2 + static_cast<std::size_t>(cutout);
  };

  scratch.slots.clear();
  scratch.slots.resize(quads_len);
  bool has_cutout = false;
  for (std::size_t qi = 0; qi < quads_len; ++qi) {
    const bool c = is_cutout(qi);
    has_cutout = has_cutout || c;
    scratch.slots[qi] = static_cast<std::uint8_t>(position(bucket_of(quad_at(qi)), c));
  }

  std::array<std::uint32_t, 7> counts{};
  std::array<std::uint32_t, 14> slot_counts{};
  std::array<float, 7> planes{};
  for (std::size_t qi = 0; qi < quads_len; ++qi) {
    const std::uint8_t part = scratch.slots[qi];
    slot_counts[part] += 1;
    const auto [b, _cut] = slot(grouped, static_cast<std::size_t>(part));
    const Bucket& bk = BUCKETS[b];
    if (bk.kind == Bucket::Kind::Side) {
      const float p = solid[qi * 4].pos[bk.axis];
      if (counts[b] == 0) {
        planes[b] = p;
      } else if (bk.positive) {
        planes[b] = std::min(planes[b], p);
      } else {
        planes[b] = std::max(planes[b], p);
      }
    }
    counts[b] += 1;
  }

  std::array<std::uint32_t, 14> slot_ends{};
  std::uint32_t total = 0;
  for (std::size_t i = 0; i < 14; ++i) {
    total += slot_counts[i];
    slot_ends[i] = total;
  }

  std::size_t nonzero_buckets = 0;
  for (std::uint32_t c : counts) {
    if (c > 0) ++nonzero_buckets;
  }

  if (has_cutout || nonzero_buckets > 1) {
    scratch.keys.clear();
    scratch.keys.reserve(quads_len);
    for (std::size_t qi = 0; qi < quads_len; ++qi) {
      const std::uint8_t part = scratch.slots[qi];
      const auto [b, _cut] = slot(grouped, static_cast<std::size_t>(part));
      std::uint32_t plane_key = 0;
      const Bucket& bk = BUCKETS[b];
      if (bk.kind == Bucket::Kind::Side && has_cutout) {
        const std::uint32_t key = total_order_key(solid[qi * 4].pos[bk.axis]);
        plane_key = bk.positive ? ~key : key;
      }
      assert(quads_len < (static_cast<std::size_t>(1) << 24));
      const std::uint64_t k = (static_cast<std::uint64_t>(part) << 56) |
                              (static_cast<std::uint64_t>(plane_key) << 24) |
                              static_cast<std::uint64_t>(qi);
      scratch.keys.push_back(k);
    }
    std::sort(scratch.keys.begin(), scratch.keys.end());

    scratch.sorted.clear();
    scratch.sorted.reserve(quads_len);
    for (std::uint64_t k : scratch.keys) {
      const std::size_t idx = static_cast<std::size_t>(k & 0xFF'FFFFu);
      scratch.sorted.push_back(quad_at(idx));
    }
    solid.clear();
    solid.resize(quads_len * 4);
    std::memcpy(solid.data(), scratch.sorted.data(), quads_len * 4 * sizeof(TerrainVertex));

    if (tints.size() == quads_len) {
      scratch.tints.clear();
      scratch.tints.reserve(quads_len);
      for (std::uint64_t k : scratch.keys) {
        const std::size_t idx = static_cast<std::size_t>(k & 0xFF'FFFFu);
        scratch.tints.push_back(tints[idx]);
      }
      tints.swap(scratch.tints);
    }
    if (sources.size() == quads_len) {
      scratch.sources.clear();
      scratch.sources.reserve(quads_len);
      for (std::uint64_t k : scratch.keys) {
        const std::size_t idx = static_cast<std::size_t>(k & 0xFF'FFFFu);
        scratch.sources.push_back(sources[idx]);
      }
      sources.swap(scratch.sources);
    }
  }

  Sides out;
  out.ends = slot_ends;
  out.grouped = grouped;
  out.split = true;
  out.planes = planes;
  return out;
}

inline Sides sort_sourced(std::vector<TerrainVertex>& solid, std::vector<std::uint32_t>& tints,
                          std::vector<TerrainSource>& sources) {
  if (!sources.empty()) {
    sources.resize(solid.size() / 4);
  }
  const bool grouped = grouped_flag().load(std::memory_order_relaxed);
  return sort_with(solid, tints, sources, grouped, sort_scratch());
}

inline Sides sort(std::vector<TerrainVertex>& solid) {
  std::vector<std::uint32_t> tints;
  std::vector<TerrainSource> sources;
  return sort_sourced(solid, tints, sources);
}

inline Sides sort_tinted(std::vector<TerrainVertex>& solid, std::vector<std::uint32_t>& tints) {
  std::vector<TerrainSource> sources;
  return sort_sourced(solid, tints, sources);
}

inline Sides sort_parts(std::vector<TerrainVertex>& solid, bool grouped) {
  std::vector<std::uint32_t> tints;
  std::vector<TerrainSource> sources;
  return sort_with(solid, tints, sources, grouped, sort_scratch());
}

} // namespace facile::renderer::mesher
