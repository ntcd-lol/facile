#include "facile/core/gfx_occlusion.hpp"

#include <algorithm>
#include <optional>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using facile::core::gfx_occlusion::ColumnSet;
using facile::core::gfx_occlusion::Columns;
using facile::core::gfx_occlusion::DVec3;
using facile::core::gfx_occlusion::Graph;
using facile::core::gfx_occlusion::Occlusion;
using facile::core::gfx_occlusion::Reach;
using facile::core::gfx_occlusion::SectionKey;
using facile::core::gfx_occlusion::floor_i32;
using facile::core::gfx_occlusion::kAllVisible;
using facile::core::gfx_occlusion::kDistantSections;
using facile::core::gfx_occlusion::kReached;
using facile::core::gfx_occlusion::kSectionDiagonal;
using facile::core::gfx_occlusion::kSteps;

namespace {

bool check(bool ok, const char* name) {
  if (!ok) std::cerr << "FAIL: " << name << "\n";
  return ok;
}

DVec3 at(SectionKey k) {
  return {static_cast<double>(k.x) * 16.0 + 8.0, static_cast<double>(k.y) * 16.0 + 8.0,
          static_cast<double>(k.z) * 16.0 + 8.0};
}

std::uint64_t connects(int a, int b) {
  return (1ULL << (a * 6 + b)) | (1ULL << (b * 6 + a));
}

std::vector<bool> reached(const Occlusion& o) {
  const auto& g = *o.graph();
  std::vector<bool> out;
  out.reserve(g.directions.size());
  for (auto d : g.directions) out.push_back((d & kReached) != 0);
  return out;
}

std::vector<bool> reference(const Columns& columns, DVec3 camera, std::int32_t radius, bool rays) {
  struct Node {
    std::uint8_t directions = 0;
    std::uint8_t sources = 0;
  };
  struct KeyHash {
    std::size_t operator()(const SectionKey& k) const noexcept {
      std::size_t h = std::hash<std::int32_t>{}(k.x);
      h ^= std::hash<std::int32_t>{}(k.y) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
      h ^= std::hash<std::int32_t>{}(k.z) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
      return h;
    }
  };
  const SectionKey from = columns.section_of(camera);
  const std::int32_t y0 = -1;
  const std::int32_t height = columns.sections() + 2;
  const std::int32_t side = 2 * radius + 1;
  auto index = [&](SectionKey k) -> std::optional<std::size_t> {
    const std::int32_t dx = k.x - from.x, dz = k.z - from.z, dy = k.y - y0;
    if (std::abs(dx) > radius || std::abs(dz) > radius || dy < 0 || dy >= height) return std::nullopt;
    return static_cast<std::size_t>(((dz + radius) * side + dx + radius) * height + dy);
  };
  auto block = [&](SectionKey k) -> std::array<std::int32_t, 3> {
    return {k.x * 16, k.y * 16 + columns.min_y(), k.z * 16};
  };
  auto axis = [&](int d) -> int { return d / 2 == 0 ? 1 : (d / 2 == 1 ? 2 : 0); };
  auto centre = block(from);
  for (auto& c : centre) c += 8;
  std::unordered_map<SectionKey, Node, KeyHash> nodes;
  std::deque<SectionKey> queue;
  if (from.y >= 0 && from.y < columns.sections()) {
    nodes[from] = {0, 0};
    queue.push_back(from);
  } else {
    const bool above = from.y >= columns.sections();
    const std::int32_t y = above ? columns.sections() - 1 : 0;
    const std::int32_t travel = above ? 0 : 1;
    const std::array<std::int64_t, 2> camera_block = {static_cast<std::int64_t>(std::floor(camera.x)),
                                                      static_cast<std::int64_t>(std::floor(camera.z))};
    struct Seed {
      std::int64_t dist2;
      SectionKey key;
      std::uint8_t directions;
    };
    std::vector<Seed> seeds;
    for (std::int32_t x = -radius; x <= radius; ++x) {
      for (std::int32_t z = -radius; z <= radius; ++z) {
        SectionKey key{from.x + x, y, from.z + z};
        std::uint8_t dirs = static_cast<std::uint8_t>(1u << travel);
        if (x > 0) dirs |= 1u << 5;
        else if (x < 0) dirs |= 1u << 4;
        if (z > 0) dirs |= 1u << 3;
        else if (z < 0) dirs |= 1u << 2;
        auto origin = block(key);
        const std::int64_t dx = camera_block[0] - static_cast<std::int64_t>(origin[0] + 8);
        const std::int64_t dz = camera_block[1] - static_cast<std::int64_t>(origin[2] + 8);
        seeds.push_back({dx * dx + dz * dz, key, dirs});
      }
    }
    std::sort(seeds.begin(), seeds.end(), [](const Seed& a, const Seed& b) {
      if (a.dist2 != b.dist2) return a.dist2 < b.dist2;
      if (a.key.x != b.key.x) return a.key.x < b.key.x;
      if (a.key.y != b.key.y) return a.key.y < b.key.y;
      if (a.key.z != b.key.z) return a.key.z < b.key.z;
      return a.directions < b.directions;
    });
    for (auto& s : seeds) {
      nodes[s.key] = {s.directions, static_cast<std::uint8_t>(1u << travel)};
      queue.push_back(s.key);
    }
  }
  while (!queue.empty()) {
    SectionKey key = queue.front();
    queue.pop_front();
    Node node = nodes[key];
    const std::uint8_t dirs = node.directions;
    const std::uint8_t sources = node.sources;
    const std::uint64_t vis = columns.get(key);
    const bool distant = std::abs(key.x - from.x) > 3 || std::abs(key.y - from.y) > 3 || std::abs(key.z - from.z) > 3;
    for (int d = 0; d < 6; ++d) {
      const auto& step = kSteps[static_cast<std::size_t>(d)];
      SectionKey next{key.x + step[0], key.y + step[1], key.z + step[2]};
      if (next.y < -1 || next.y > columns.sections() || !index(next)) continue;
      if ((dirs & (1u << (d ^ 1))) != 0) continue;
      if (sources != 0) {
        bool can = false;
        for (int s = 0; s < 6; ++s) {
          if ((sources & (1u << s)) != 0 && (vis & (1ULL << ((s ^ 1) * 6 + d))) != 0) {
            can = true;
            break;
          }
        }
        if (!can) continue;
      }
      if (rays && distant) {
        auto origin = block(key);
        auto maxc = [&](int c) -> bool {
          if (c == axis(d)) return centre[c] > origin[c];
          return centre[c] < origin[c];
        };
        std::array<double, 3> checkp = {static_cast<double>(origin[0] + (maxc(0) ? 16 : 0)),
                                        static_cast<double>(origin[1] + (maxc(1) ? 16 : 0)),
                                        static_cast<double>(origin[2] + (maxc(2) ? 16 : 0))};
        auto len3 = [](std::array<double, 3> v) { return std::sqrt(v[0] * v[0] + (v[1] * v[1] + v[2] * v[2])); };
        std::array<double, 3> to = {camera.x - checkp[0], camera.y - checkp[1], camera.z - checkp[2]};
        const double inv = 1.0 / len3(to);
        std::array<double, 3> stepv = {to[0] * inv * 28.0, to[1] * inv * 28.0, to[2] * inv * 28.0};
        bool visible = true;
        while (true) {
          std::array<double, 3> diff = {checkp[0] - camera.x, checkp[1] - camera.y, checkp[2] - camera.z};
          if (!(diff[0] * diff[0] + (diff[1] * diff[1] + diff[2] * diff[2]) > 3600.0)) break;
          for (int c = 0; c < 3; ++c) checkp[c] += stepv[c];
          const std::int32_t max_y = columns.min_y() + columns.sections() * 16 - 1;
          if (checkp[1] > static_cast<double>(max_y) || checkp[1] < static_cast<double>(columns.min_y())) break;
          SectionKey section{floor_i32(checkp[0]) >> 4, (floor_i32(checkp[1]) - columns.min_y()) >> 4,
                             floor_i32(checkp[2]) >> 4};
          if (nodes.find(section) == nodes.end()) {
            visible = false;
            break;
          }
        }
        if (!visible) continue;
      }
      auto it = nodes.find(next);
      if (it != nodes.end()) {
        it->second.sources |= static_cast<std::uint8_t>(1u << d);
      } else {
        nodes[next] = {static_cast<std::uint8_t>(dirs | (1u << d)), static_cast<std::uint8_t>(1u << d)};
        queue.push_back(next);
      }
    }
  }
  std::vector<bool> out(static_cast<std::size_t>(side * side * height), false);
  for (const auto& kv : nodes) {
    out[*index(kv.first)] = true;
  }
  return out;
}

void random_world(Occlusion& o, std::uint64_t seed, int count, std::int32_t spread) {
  auto next = [&]() {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
  };
  const std::uint64_t span = static_cast<std::uint64_t>(2 * spread + 1);
  for (int i = 0; i < count; ++i) {
    const std::uint64_t r = next();
    SectionKey key{static_cast<std::int32_t>(r % span) - spread, static_cast<std::int32_t>((r >> 8) % 6),
                   static_cast<std::int32_t>((r >> 16) % span) - spread};
    std::uint64_t vis = 0;
    switch ((r >> 40) & 3u) {
      case 0: vis = next() & next() & next(); break;
      case 1: vis = next(); break;
      default: vis = next() | next(); break;
    }
    o.set(key, vis & kAllVisible);
  }
}

}  // namespace

int main() {
  bool ok = true;

  ok &= check(kSectionDiagonal == std::ceil(std::sqrt(3.0) * 16.0), "constants");
  ok &= check(kDistantSections == 3, "distant sections");
  {
    double x = -40000.0;
    while (x < 40000.0) {
      for (double v : {x, x + 0.5, x - 1e-9, x + 1e-9, -x}) {
        ok &= check(floor_i32(v) == static_cast<std::int32_t>(std::floor(v)), "floor");
      }
      x += 0.37;
    }
  }

  {
    Occlusion o(0, 4);
    o.settle(at({0, 1, 0}), 2);
    for (int x = -2; x <= 2; ++x)
      for (int z = -2; z <= 2; ++z)
        for (int y = -1; y <= 4; ++y) ok &= check(o.contains({x, y, z}), "open space");
    ok &= check(!o.contains({3, 1, 0}), "outside box");
  }

  {
    Occlusion o(0, 4);
    for (auto s : kSteps) o.set({s[0], 1 + s[1], s[2]}, 0);
    o.settle(at({0, 1, 0}), 3);
    ok &= check(o.contains({1, 1, 0}), "neighbour seen");
    ok &= check(!o.contains({2, 1, 0}), "behind wall hidden");
    o.set({1, 1, 0}, kAllVisible);
    o.settle(at({0, 1, 0}), 3);
    ok &= check(o.contains({2, 1, 0}), "opened wall");
  }

  {
    ok &= check(!Occlusion(0, 4).visible_for_camera({0, 1, 0}, {0, 1, 0}).has_value(), "no graph visible_for_camera");
    Occlusion o(0, 4);
    o.settle(at({0, 1, 0}), 2);
    SectionKey from{0, 1, 0};
    for (int x = -2; x <= 2; ++x)
      for (int z = -2; z <= 2; ++z)
        for (int y = -1; y <= 4; ++y)
          ok &= check(o.visible_for_camera({x, y, z}, from) == std::optional<bool>(o.contains({x, y, z})),
                      "visible_for_camera inside");
    for (SectionKey k : {SectionKey{3, 1, 0}, {-3, 1, 0}, {0, 1, 3}, {0, 1, -3}, {0, -2, 0}, {0, 5, 0}})
      ok &= check(!o.visible_for_camera(k, from).has_value(), "visible_for_camera outside");
    ok &= check(!o.visible_for_camera({0, 1, 0}, {1, 1, 0}).has_value(), "visible_for_camera other camera");
  }

  {
    Occlusion o(0, 4);
    o.set({1, 1, 1}, connects(2, 5));
    for (SectionKey k : {SectionKey{2, 1, 0}, {2, 0, 1}, {2, 2, 1}}) o.set(k, 0);
    o.settle(at({0, 1, 0}), 3);
    const auto& g = *o.graph();
    auto i = g.index({1, 1, 1});
    ok &= check(i.has_value(), "index");
    ok &= check(g.entered[*i] == static_cast<std::uint8_t>((1u << 2) | (1u << 4)), "entered faces");
    ok &= check(o.contains({2, 1, 1}), "seen through north face");
  }

  {
    Occlusion o(0, 4);
    for (auto s : kSteps) o.set({s[0], 1 + s[1], s[2]}, 0);
    DVec3 camera = at({0, 1, 0});
    o.settle(camera, 3);
    ok &= check(!o.contains({2, 1, 0}), "closed before partial");
    o.set({1, 1, 0}, kAllVisible);
    o.update(camera, 3);
    ok &= check(o.contains({2, 1, 0}), "partial open");
    ok &= check(o.contains({3, 1, 0}), "partial open far");
    o.set({1, 1, 0}, 0);
    o.settle(camera, 3);
    o.settle(camera, 3);
    ok &= check(!o.contains({2, 1, 0}), "closed after full search");
  }

  {
    for (SectionKey from : {SectionKey{0, 6, 0}, {0, 9, 0}, {2, 40, -1}, {0, -1, 0}, {1, -7, 0}}) {
      Occlusion o(0, 6);
      o.settle(at(from), 3);
      for (int x = -1; x <= 5; ++x)
        for (int z = -4; z <= 2; ++z)
          for (int y = 0; y < 6; ++y) {
            const bool inside = std::abs(x - from.x) <= 3 && std::abs(z - from.z) <= 3;
            ok &= check(o.contains({x, y, z}) == inside, "outside world sees top/bottom");
          }
      ok &= check(!o.contains(from), "camera outside not in world");
    }
  }

  {
    Occlusion o(0, 6);
    for (int x = -3; x <= 3; ++x)
      for (int z = -3; z <= 3; ++z) o.set({x, 5, z}, 0);
    o.settle(at({0, 30, 0}), 3);
    ok &= check(o.contains({0, 5, 0}) && o.contains({3, 5, -3}), "top seen");
    ok &= check(!o.contains({0, 4, 0}) && !o.contains({2, 1, 2}), "under lid hidden");
    ok &= check(!o.contains({0, 6, 0}), "seed no step up");
    o.settle(at({0, -9, 0}), 3);
    ok &= check(o.contains({0, 0, 0}) && o.contains({1, 4, 1}) && o.contains({1, 5, 1}), "from below");
    ok &= check(!o.contains({0, -1, 0}), "seed no step down");
  }

  {
    std::size_t hidden = 0, rayed = 0;
    for (std::uint64_t seed : {0x9e3779b9ULL, 7ULL, 0xdeadbeefULL}) {
      for (auto cfg : {std::array<int, 3>{6, 900, 6}, std::array<int, 3>{12, 2600, 12}}) {
        Occlusion o(0, 6);
        random_world(o, seed, cfg[1], cfg[0]);
        for (SectionKey from : {SectionKey{0, 2, 0}, {3, 0, -2}, {-5, 5, 4}, {1, -1, 1}, {0, 7, 0}}) {
          DVec3 camera = at(from);
          camera.x += 3.3; camera.y += -5.7; camera.z += 1.9;
          o.settle(camera, cfg[2]);
          o.settle(camera, cfg[2]);
          auto r = reached(o);
          auto ref = reference(o.columns(), camera, cfg[2], true);
          ok &= check(r == ref, "same as vanilla");
          auto no_rays = reference(o.columns(), camera, cfg[2], false);
          for (std::size_t i = 0; i < r.size(); ++i) if (no_rays[i] && !r[i]) ++rayed;
          for (bool v : r) if (!v) ++hidden;
        }
      }
    }
    ok &= check(hidden > 1000, "worlds hide sections");
    ok &= check(rayed > 100, "distant rays cull");
  }

  {
    Occlusion o(0, 4);
    for (int z = -2; z <= 2; ++z)
      for (int y = -1; y <= 4; ++y) o.set({2, y, z}, 0);
    DVec3 camera = at({0, 1, 0});
    o.settle(camera, 12);
    auto no_rays = reference(o.columns(), camera, 12, false);
    const auto& g = *o.graph();
    auto behind = g.index({9, 1, 3});
    ok &= check(behind.has_value() && no_rays[*behind], "reached around edge");
    ok &= check(!o.contains({9, 1, 3}), "distant behind wall culled");
    ok &= check(o.contains({9, 1, 9}), "off to side seen");
  }

  {
    Occlusion o(0, 6);
    random_world(o, 0x51ed2701ULL, 900, 6);
    DVec3 camera = at({0, 2, 0});
    o.settle(camera, 6);
    ColumnSet some;
    for (int x = -6; x <= 6; ++x) for (int z = -1; z <= 1; ++z) some.insert({x, z});
    Occlusion expected(0, 6);
    for (const auto& kv : o.columns().map()) {
      if (some.find(kv.first) != some.end()) continue;
      for (std::size_t y = 0; y < kv.second.size(); ++y) expected.set({kv.first.x, static_cast<std::int32_t>(y), kv.first.z}, kv.second[y]);
    }
    o.remove_columns(some);
    o.settle(camera, 6);
    expected.settle(camera, 6);
    ok &= check(o.graph()->directions == expected.graph()->directions, "remove some columns");

    ColumnSet all;
    for (const auto& kv : o.columns().map()) all.insert(kv.first);
    o.remove_columns(all);
    ok &= check(o.contains({40, 3, 40}), "all removed no graph culls");
    random_world(o, 0x2545f491ULL, 900, 6);
    Occlusion arrived(0, 6);
    random_world(arrived, 0x2545f491ULL, 900, 6);
    o.settle(camera, 6);
    arrived.settle(camera, 6);
    ok &= check(o.graph()->directions == arrived.graph()->directions, "remove all then rebuild");
  }

  {
    Occlusion o(0, 4);
    auto first = o.generation();
    ok &= check(!o.reach().has_value(), "no reach without graph");
    for (auto s : kSteps) o.set({s[0], 1 + s[1], s[2]}, 0);
    o.settle(at({0, 1, 0}), 3);
    ok &= check(o.generation() != first, "generation changed on search");
    auto reach = o.reach();
    ok &= check(reach.has_value(), "reach exists");
    ok &= check(o.reach_is_exact(), "reach exact");
    ok &= check(reach->contains({0, 1, 0}) == o.contains({0, 1, 0}), "reach contains matches");
    ok &= check(reach->contains({2, 1, 0}) == o.contains({2, 1, 0}), "reach contains hidden matches");
  }

  if (ok) {
    std::cout << "ok\n";
    return 0;
  }
  return 1;
}
