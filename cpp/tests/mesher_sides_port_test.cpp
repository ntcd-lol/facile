#include "facile/renderer/mesher/sides.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

using facile::renderer::mesher::OPAQUE_LAYER;
using facile::renderer::mesher::Part;
using facile::renderer::mesher::Sides;
using facile::renderer::mesher::TerrainSource;
using facile::renderer::mesher::TerrainVertex;

std::array<TerrainVertex, 4> quad(std::array<std::array<float, 3>, 4> corners, std::uint16_t layer) {
  std::array<TerrainVertex, 4> q{};
  for (std::size_t i = 0; i < 4; ++i) {
    q[i] = TerrainVertex::make(corners[i], {0.0F, 0.0F}, layer, 0, 0);
  }
  return q;
}

std::vector<TerrainVertex> cube(std::array<float, 3> origin, std::uint16_t layer) {
  const float x = origin[0], y = origin[1], z = origin[2];
  const float a = x + 1.0F, b = y + 1.0F, c = z + 1.0F;
  const std::array<std::array<std::array<float, 3>, 4>, 6> faces{{
      {{{{a, y, z}}, {{a, b, z}}, {{a, b, c}}, {{a, y, c}}}},
      {{{{x, y, z}}, {{x, y, c}}, {{x, b, c}}, {{x, b, z}}}},
      {{{{x, b, z}}, {{x, b, c}}, {{a, b, c}}, {{a, b, z}}}},
      {{{{x, y, z}}, {{a, y, z}}, {{a, y, c}}, {{x, y, c}}}},
      {{{{x, y, c}}, {{a, y, c}}, {{a, b, c}}, {{x, b, c}}}},
      {{{{x, y, z}}, {{x, b, z}}, {{a, b, z}}, {{a, y, z}}}},
  }};
  std::vector<TerrainVertex> out;
  out.reserve(24);
  for (const auto& f : faces) {
    auto q = quad(f, layer);
    for (auto& v : q) out.push_back(v);
  }
  return out;
}

std::array<std::uint32_t, 7> bucket_ends(const Sides& sides) {
  if (sides.grouped) {
    std::cerr << "bucket_ends called on grouped sides\n";
    std::abort();
  }
  std::array<std::uint32_t, 7> e{};
  for (std::size_t b = 0; b < 7; ++b) e[b] = sides.ends[b * 2 + 1];
  return e;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> runs(const Sides& sides,
                                                          std::array<float, 3> eye) {
  std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
  sides.visible(eye, [&](std::uint32_t first, std::uint32_t count) { out.push_back({first, count}); });
  return out;
}

std::vector<std::uint16_t> front_facing(const std::vector<TerrainVertex>& solid,
                                        std::array<float, 3> eye) {
  std::vector<std::uint16_t> out;
  const std::size_t quads = solid.size() / 4;
  auto sub = [](std::array<float, 3> a, std::array<float, 3> b) -> std::array<float, 3> {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
  };
  for (std::size_t qi = 0; qi < quads; ++qi) {
    const TerrainVertex* q = &solid[qi * 4];
    const std::array<std::array<int, 3>, 2> tris{{{{0, 1, 2}}, {{0, 2, 3}}}};
    bool faces = false;
    for (const auto& t : tris) {
      const auto e1 = sub(q[t[1]].pos, q[t[0]].pos);
      const auto e2 = sub(q[t[2]].pos, q[t[0]].pos);
      const std::array<float, 3> n{
          e1[1] * e2[2] - e1[2] * e2[1],
          e1[2] * e2[0] - e1[0] * e2[2],
          e1[0] * e2[1] - e1[1] * e2[0],
      };
      const auto to_eye = sub(eye, q[t[0]].pos);
      if (n[0] * to_eye[0] + n[1] * to_eye[1] + n[2] * to_eye[2] > 0.0F) {
        faces = true;
        break;
      }
    }
    if (faces) out.push_back(q[0].layer);
  }
  return out;
}

bool same_bytes(const std::vector<TerrainVertex>& a, const std::vector<TerrainVertex>& b) {
  return a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(TerrainVertex)) == 0;
}

int test_cube_faces() {
  facile::renderer::mesher::group_parts(false);
  auto solid = cube({3.0F, 4.0F, 5.0F}, 0);
  for (std::size_t i = 0; i < solid.size(); ++i) {
    solid[i].layer = static_cast<std::uint16_t>(i / 4);
  }
  const Sides sides = facile::renderer::mesher::sort(solid);
  const auto ends = bucket_ends(sides);
  const std::array<std::uint32_t, 7> want_ends{1, 2, 2, 3, 4, 5, 6};
  if (ends != want_ends) { std::cerr << "cube bucket ends mismatch\n"; return 1; }
  std::vector<std::uint16_t> layers;
  for (std::size_t i = 0; i < solid.size(); i += 4) layers.push_back(solid[i].layer);
  const std::vector<std::uint16_t> want_layers{0, 4, 2, 5, 1, 3};
  if (layers != want_layers) { std::cerr << "cube layer order mismatch\n"; return 2; }
  if (sides.planes[0] != 4.0F || sides.planes[5] != 3.0F || sides.planes[3] != 5.0F) {
    std::cerr << "cube planes mismatch\n"; return 3;
  }
  return 0;
}

int test_runs_hold_every_front_face() {
  facile::renderer::mesher::group_parts(false);
  std::vector<TerrainVertex> solid;
  std::uint16_t layer = 0;
  const std::array<std::array<float, 3>, 4> origins{{{{0,0,0}}, {{7,3,12}}, {{15,15,15}}, {{2,9,4}}}};
  for (auto origin : origins) {
    auto c = cube(origin, 0);
    for (std::size_t i = 0; i < c.size(); i += 4) {
      for (int k = 0; k < 4; ++k) c[i + k].layer = layer;
      ++layer;
    }
    solid.insert(solid.end(), c.begin(), c.end());
  }
  auto slope = quad({{{{1,1,1}}, {{2,1,1}}, {{2,2,2}}, {{1,2,2}}}}, layer++);
  auto bowtie = quad({{{{5,1,1}}, {{5,2,2}}, {{5,1,2}}, {{5,2,1}}}}, layer++);
  for (auto& v : slope) solid.push_back(v);
  for (auto& v : bowtie) solid.push_back(v);
  const Sides sides = facile::renderer::mesher::sort(solid);
  if (sides.quads() != static_cast<std::uint32_t>(layer)) {
    std::cerr << "quad count mismatch\n"; return 1;
  }
  const std::array<float, 8> eyes{-20.0F, -0.5F, 0.0F, 3.5F, 8.0F, 15.99F, 16.0F, 30.0F};
  for (float x : eyes) for (float y : eyes) for (float z : eyes) {
    const std::array<float, 3> eye{x, y, z};
    std::vector<std::uint16_t> drawn;
    sides.visible(eye, [&](std::uint32_t first, std::uint32_t count) {
      for (std::uint32_t i = 0; i < count; ++i) drawn.push_back(solid[(first + i) * 4].layer);
    });
    for (std::uint16_t l : front_facing(solid, eye)) {
      if (std::find(drawn.begin(), drawn.end(), l) == drawn.end()) {
        std::cerr << "missing front face\n"; return 2;
      }
    }
  }
  return 0;
}

int test_runs_merge() {
  facile::renderer::mesher::group_parts(false);
  auto solid = cube({0,0,0}, 0);
  const Sides sides = facile::renderer::mesher::sort(solid);
  auto r1 = runs(sides, {8,8,8});
  if (r1 != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,3}}) { std::cerr<<"merge1\n"; return 1; }
  auto r2 = runs(sides, {-8,-8,-8});
  if (r2 != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{3,3}}) { std::cerr<<"merge2\n"; return 2; }
  auto r3 = runs(sides, {-8,8,8});
  if (r3 != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{1,2},{4,1}}) { std::cerr<<"merge3\n"; return 3; }
  auto r4 = runs(sides, {0.5F,0.5F,0.5F});
  if (!r4.empty()) { std::cerr<<"inside\n"; return 4; }
  auto r5 = runs(sides, {0.5F,1.0F,0.5F});
  if (r5 != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{2,1}}) { std::cerr<<"margin\n"; return 5; }
  return 0;
}

int test_eye_and_mirror() {
  facile::renderer::mesher::group_parts(false);
  auto solid = cube({0,0,0}, 0);
  const Sides sides = facile::renderer::mesher::sort(solid);
  auto both = [&](std::array<float,3> eye, float low) {
    std::vector<std::pair<std::uint32_t,std::uint32_t>> out;
    sides.visible_from(eye, low, Part::All, [&](std::uint32_t f, std::uint32_t c){ out.push_back({f,c}); });
    return out;
  };
  if (runs(sides,{8,8,8}) != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,3}}) return 1;
  if (both({8,8,8}, -8.0F) != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,3},{5,1}}) return 2;
  if (both({8,8,8}, 0.5F) != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,3}}) return 3;
  if (both({-8,8,-8}, -8.0F) != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{2,4}}) return 4;
  return 0;
}

int test_parts_opaque_cutout() {
  std::vector<TerrainVertex> base;
  std::uint16_t id = 0;
  const std::array<std::tuple<std::array<float,3>, bool>, 3> blocks{{
      std::tuple<std::array<float,3>,bool>{{0,0,0}, true},
      std::tuple<std::array<float,3>,bool>{{4,2,6}, false},
      std::tuple<std::array<float,3>,bool>{{9,5,3}, true},
  }};
  for (auto [origin, opaque] : blocks) {
    auto c = cube(origin, 0);
    for (std::size_t i = 0; i < c.size(); i += 4) {
      const std::uint16_t layer = static_cast<std::uint16_t>(id | (opaque ? OPAQUE_LAYER : 0));
      for (int k=0;k<4;++k) c[i+k].layer = layer;
      base.insert(base.end(), c.begin()+i, c.begin()+i+4);
      ++id;
    }
  }
  for (bool grouped : {false, true}) {
    auto solid = base;
    const Sides sides = facile::renderer::mesher::sort_parts(solid, grouped);
    std::vector<std::uint16_t> layers;
    for (std::size_t i=0;i<solid.size();i+=4) layers.push_back(solid[i].layer);
    const std::array<std::array<float,3>,3> eyes{{{{20,30,-10}}, {{-5,1,4}}, {{5,3,7}}}};
    for (auto eye : eyes) {
      auto quads = [&](Part part) {
        std::vector<std::uint16_t> out;
        sides.visible_from(eye, eye[1], part, [&](std::uint32_t first, std::uint32_t count){
          for (std::uint32_t i=0;i<count;++i) out.push_back(layers[first+i]);
        });
        std::sort(out.begin(), out.end());
        return out;
      };
      auto facing = front_facing(solid, eye);
      std::sort(facing.begin(), facing.end());
      auto opaque_q = quads(Part::Opaque);
      auto cutout_q = quads(Part::Cutout);
      for (auto l : opaque_q) if ((l & OPAQUE_LAYER)==0) { std::cerr<<"opaque has cutout\n"; return 1; }
      for (auto l : cutout_q) if ((l & OPAQUE_LAYER)!=0) { std::cerr<<"cutout has opaque\n"; return 2; }
      for (auto l : facing) {
        const auto& mine = (l & OPAQUE_LAYER) ? opaque_q : cutout_q;
        if (std::find(mine.begin(), mine.end(), l) == mine.end()) { std::cerr<<"missing facing\n"; return 3; }
      }
      auto both_q = opaque_q; both_q.insert(both_q.end(), cutout_q.begin(), cutout_q.end());
      std::sort(both_q.begin(), both_q.end());
      if (both_q != quads(Part::All)) { std::cerr<<"all mismatch\n"; return 4; }
    }
    std::vector<std::pair<std::uint32_t,std::uint32_t>> every_runs;
    sides.every(Part::Opaque, [&](std::uint32_t f,std::uint32_t c){ every_runs.push_back({f,c}); });
    sides.every(Part::Cutout, [&](std::uint32_t f,std::uint32_t c){ every_runs.push_back({f,c}); });
    std::uint32_t total = 0; for (auto [f,c]:every_runs) total += c;
    if (total != sides.quads()) { std::cerr<<"every total\n"; return 5; }
    if (grouped) {
      int count = 0;
      sides.visible_from({20,30,-10}, 30, Part::Opaque, [&](std::uint32_t,std::uint32_t){ ++count; });
      if (count != 2) { std::cerr<<"grouped run count "<<count<<"\n"; return 6; }
    }
  }
  return 0;
}

int test_unsorted() {
  facile::renderer::mesher::group_parts(false);
  auto s9 = Sides::unsorted(9);
  for (Part part : {Part::Opaque, Part::Cutout}) {
    std::vector<std::pair<std::uint32_t,std::uint32_t>> out;
    s9.every(part, [&](std::uint32_t f,std::uint32_t c){ out.push_back({f,c}); });
    if (out != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,9}}) return 1;
  }
  if (s9.quads() != 9) return 2;
  if (runs(s9, {-100,-100,-100}) != std::vector<std::pair<std::uint32_t,std::uint32_t>>{{0,9}}) return 3;
  if (!runs(Sides::unsorted(0), {0,0,0}).empty()) return 4;
  return 0;
}

int test_one_bucket_keeps_mesh() {
  facile::renderer::mesher::group_parts(false);
  std::vector<TerrainVertex> solid;
  for (int i=0;i<3;++i) {
    auto q = quad({{{{1,0,0}}, {{1,1,0}}, {{1,1,1}}, {{1,0,1}}}}, static_cast<std::uint16_t>(i));
    for (auto& v:q) solid.push_back(v);
  }
  auto before = solid;
  const Sides sides = facile::renderer::mesher::sort(solid);
  const auto ends = bucket_ends(sides);
  if (ends != std::array<std::uint32_t,7>{3,3,3,3,3,3,3}) return 1;
  if (!same_bytes(solid, before)) return 2;
  return 0;
}

int test_front_to_back_positive() {
  facile::renderer::mesher::group_parts(false);
  std::vector<TerrainVertex> solid;
  for (auto [x, layer] : std::vector<std::pair<float,std::uint16_t>>{{1.0F,10},{3.0F,30},{3.0F,31}}) {
    auto q = quad({{{{x,0,0}}, {{x,1,0}}, {{x,1,1}}, {{x,0,1}}}}, layer);
    for (auto& v:q) solid.push_back(v);
  }
  facile::renderer::mesher::sort(solid);
  std::vector<std::uint16_t> layers;
  for (std::size_t i=0;i<solid.size();i+=4) layers.push_back(solid[i].layer);
  if (layers != std::vector<std::uint16_t>{30,31,10}) return 1;
  return 0;
}

int test_front_to_back_negative() {
  facile::renderer::mesher::group_parts(false);
  std::vector<TerrainVertex> solid;
  for (auto [x, layer] : std::vector<std::pair<float,std::uint16_t>>{{3.0F,30},{1.0F,10},{2.0F,20}}) {
    auto q = quad({{{{x,0,0}}, {{x,0,1}}, {{x,1,1}}, {{x,1,0}}}}, layer);
    for (auto& v:q) solid.push_back(v);
  }
  facile::renderer::mesher::sort(solid);
  std::vector<std::uint16_t> layers;
  for (std::size_t i=0;i<solid.size();i+=4) layers.push_back(solid[i].layer);
  if (layers != std::vector<std::uint16_t>{10,20,30}) return 1;
  return 0;
}

int test_integer_keys_match_stable_sort() {
  auto total_order_key = [](float v) -> std::uint32_t { return facile::renderer::mesher::total_order_key(v); };
  auto reference = [&](const std::vector<TerrainVertex>& solid, bool grouped) {
    const std::size_t quads = solid.size() / 4;
    bool has_cutout = false;
    for (std::size_t i=0;i<quads;++i) if ((solid[i*4].layer & OPAQUE_LAYER)==0) has_cutout = true;
    std::vector<TerrainVertex> out;
    out.reserve(solid.size());
    for (std::size_t n=0;n<14;++n) {
      const auto [b, cutout] = facile::renderer::mesher::slot(grouped, n);
      std::vector<std::array<TerrainVertex,4>> part;
      for (std::size_t qi=0; qi<quads; ++qi) {
        const std::array<TerrainVertex,4> q{solid[qi*4],solid[qi*4+1],solid[qi*4+2],solid[qi*4+3]};
        const std::size_t qb = facile::renderer::mesher::bucket_of(q);
        const bool qc = (q[0].layer & OPAQUE_LAYER) == 0;
        if (qb == b && qc == cutout) part.push_back(q);
      }
      const auto& bk = facile::renderer::mesher::BUCKETS[b];
      if (bk.kind == facile::renderer::mesher::Bucket::Kind::Side && has_cutout) {
        const std::size_t axis = bk.axis;
        const bool positive = bk.positive;
        std::stable_sort(part.begin(), part.end(), [&](auto& a, auto& bq){
          const float av = a[0].pos[axis], bv = bq[0].pos[axis];
          const std::uint32_t ak = total_order_key(av), bk2 = total_order_key(bv);
          // Rust: positive => b.total_cmp(&a), else a.total_cmp(&b)
          if (positive) return bk2 < ak;
          return ak < bk2;
        });
      }
      for (auto& q : part) for (auto& v : q) out.push_back(v);
    }
    return out;
  };

  std::uint64_t state = 0x2545F4914F6CDD1DuLL;
  auto next = [&]() -> std::uint64_t {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  for (int round=0; round<100; ++round) {
    const bool grouped = (round % 2) == 1;
    std::vector<TerrainVertex> solid;
    const std::uint64_t nquads = next() % 300;
    for (std::uint64_t i=0;i<nquads;++i) {
      std::array<float,3> origin{};
      for (int k=0;k<3;++k) origin[k] = static_cast<float>(next() % 34) / 2.0F - 0.5F;
      if (next() % 9 == 0) for (int k=0;k<3;++k) origin[k] = -origin[k];
      const std::uint16_t layer = (round % 3 == 0) ? OPAQUE_LAYER : static_cast<std::uint16_t>((next() % 2) * OPAQUE_LAYER);
      auto faces = cube(origin, layer);
      const std::size_t face = static_cast<std::size_t>(next() % 6);
      solid.insert(solid.end(), faces.begin() + face*4, faces.begin() + face*4 + 4);
    }
    auto expected = reference(solid, grouped);
    const Sides sides = facile::renderer::mesher::sort_parts(solid, grouped);
    if (!same_bytes(solid, expected)) {
      std::cerr << "integer key sort mismatch round " << round << "\n";
      return 1;
    }
    if (sides.quads() != static_cast<std::uint32_t>(solid.size() / 4)) {
      std::cerr << "quads count mismatch round " << round << "\n";
      return 2;
    }
  }
  return 0;
}

} // namespace

int main() {
  struct Case { const char* name; int (*fn)(); };
  const Case cases[] = {
      {"cube_faces_go_to_their_buckets_in_order", test_cube_faces},
      {"the_drawn_runs_hold_every_quad_that_faces_the_eye", test_runs_hold_every_front_face},
      {"runs_merge_across_hidden_and_empty_buckets", test_runs_merge},
      {"an_eye_and_its_mirror_below_see_the_faces_of_both", test_eye_and_mirror},
      {"each_part_draws_its_own_quads_facing_the_eye", test_parts_opaque_cutout},
      {"unsorted_meshes_draw_everything_in_each_part", test_unsorted},
      {"one_bucket_keeps_the_mesh_as_it_is", test_one_bucket_keeps_mesh},
      {"front_to_back_sort_orders_positive_faces_and_keeps_ties_stable", test_front_to_back_positive},
      {"front_to_back_sort_orders_negative_faces_toward_the_eye", test_front_to_back_negative},
      {"integer_keys_sort_as_the_stable_sort_did", test_integer_keys_match_stable_sort},
  };
  for (const auto& c : cases) {
    facile::renderer::mesher::group_parts(false);
    const int r = c.fn();
    if (r != 0) {
      std::cerr << "FAILED: " << c.name << " (" << r << ")\n";
      return 1;
    }
  }
  std::cout << "ok\n";
  return 0;
}
