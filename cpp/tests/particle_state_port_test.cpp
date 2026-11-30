#include "facile/core/particle_state.hpp"
#include "facile/core/random.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

using facile::core::LegacyRandom;
namespace ps = facile::core::particle_state;

static bool approx(float a, float b, float eps = 1e-6f) { return std::fabs(a - b) <= eps; }
static bool approx_d(double a, double b, double eps = 1e-12) { return std::fabs(a - b) <= eps; }

int main() {
  // mod_curve: clamp and interpolate over lifetime (mirrors Rust mod_curves_clamp_and_interpolate_over_lifetime).
  {
    if (!approx(ps::mod_curve({0.0f, 2.0f}, -1, 4), 0.0f) ||
        !approx(ps::mod_curve({0.0f, 2.0f}, 0, 4), 0.0f) ||
        !approx(ps::mod_curve({0.0f, 2.0f}, 1, 4), 0.5f) ||
        !approx(ps::mod_curve({0.0f, 2.0f}, 4, 4), 2.0f) ||
        !approx(ps::mod_curve({0.0f, 2.0f}, 5, 4), 2.0f) ||
        !approx(ps::mod_curve({1.0f, 0.0f}, 1, 4), 0.75f) ||
        !approx(ps::mod_curve({0.5f, 0.5f}, 2, 4), 0.5f) ||
        !approx(ps::mod_curve({0.0f, 1.0f}, 1, 1), 1.0f)) {
      std::cerr << "mod_curve\n";
      return 1;
    }
  }

  // lifetime_alpha: Particle.LifetimeAlpha.currentAlphaForAge (mirrors Rust lifetime_alpha_interpolates).
  {
    const std::array<float, 4> a{0.0f, 0.6f, 0.25f, 1.0f};
    if (!approx(ps::lifetime_alpha(a, 0, 40, 0.0f), 0.0f) ||
        !approx(ps::lifetime_alpha(a, 40, 40, 0.0f), 0.6f)) {
      std::cerr << "lifetime_alpha\n";
      return 1;
    }
  }

  // Size curves follow vanilla formulas (mirrors Rust sizes_follow_vanilla_curves).
  {
    const float flame = ps::quad_size(ps::ParticleSizeCurve::Flame, 1.0f, 5, 10, 0.0f);
    if (!approx(flame, 1.0f - 0.25f * 0.5f)) {
      std::cerr << "size flame\n";
      return 1;
    }
    const float grow = ps::quad_size(ps::ParticleSizeCurve::GrowIn, 1.0f, 0, 10, 0.1f);
    if (!approx(grow, (0.1f / 10.0f) * 32.0f)) {
      std::cerr << "size grow\n";
      return 1;
    }
    const float portal = ps::quad_size(ps::ParticleSizeCurve::Portal, 2.0f, 5, 10, 0.0f);
    if (!approx(portal, 2.0f * (1.0f - 0.5f * 0.5f))) {
      std::cerr << "size portal\n";
      return 1;
    }
    const float reverse = ps::quad_size(ps::ParticleSizeCurve::ReversePortal, 1.0f, 3, 10, 0.0f);
    if (!approx(reverse, 1.0f * (1.0f - 3.0f / 15.0f))) {
      std::cerr << "size reverse\n";
      return 1;
    }
  }

  // fade_amount and lifetime_progress (FireflyParticle).
  {
    if (!approx(ps::fade_amount(0.15f, 0.1f, 0.3f), 0.5f) ||
        !approx(ps::fade_amount(0.95f, 0.1f, 0.3f), 0.5f) ||
        !approx(ps::fade_amount(0.5f, 0.1f, 0.3f), 1.0f)) {
      std::cerr << "fade_amount\n";
      return 1;
    }
    if (!approx(ps::lifetime_progress(5, 10, 0.0f), 0.5f)) {
      std::cerr << "lifetime_progress\n";
      return 1;
    }
  }

  // LivingEntity.handleEntityEvent(46) teleport particles span old and new boxes.
  {
    LegacyRandom random(1);
    std::vector<std::pair<std::array<double, 3>, std::array<double, 3>>> samples;
    ps::living_teleport_particles(random, {0.0, 1.0, 0.0}, {8.0, 1.0, 0.0}, 0.6, 1.8,
                                  [&](std::array<double, 3> p, std::array<double, 3> v) { samples.push_back({p, v}); });
    if (samples.size() != 128) { std::cerr << "teleport count\n"; return 1; }
    const auto& first = samples.front().first;
    const auto& last = samples.back().first;
    if (!(std::fabs(first[0]) <= 0.6 && first[1] >= 1.0 && first[1] < 2.8 && std::fabs(first[2]) <= 0.6)) {
      std::cerr << "teleport first\n"; return 1;
    }
    if (!(last[0] >= 7.4 && last[0] < 8.6 && last[1] >= 1.0 && last[1] < 2.8 && std::fabs(last[2]) <= 0.6)) {
      std::cerr << "teleport last\n"; return 1;
    }
    double edge = 0.0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
      const double along = (static_cast<double>(i) / 127.0) * 8.0;
      edge = std::max(edge, std::fabs(samples[i].first[0] - along));
    }
    if (edge <= 0.45) { std::cerr << "teleport edge " << edge << "\n"; return 1; }
    for (const auto& [p, v] : samples) {
      (void)p;
      for (double c : v) {
        if (!(c > -0.1 && c < 0.1)) { std::cerr << "teleport vel\n"; return 1; }
      }
    }
  }

  // Mining particles follow slab and trapdoor height.
  {
    for (double height : {0.5, 3.0 / 16.0}) {
      const std::array<std::array<double, 6>, 1> boxes{{{0.0, 0.0, 0.0, 1.0, height, 1.0}}};
      LegacyRandom r(1);
      auto p = ps::breaking_position(r, {2, 97, 3}, {0, 1, 0}, boxes);
      if (!p || !approx_d((*p)[1], 97.0 + height + static_cast<double>(0.1f))) {
        std::cerr << "slab top\n"; return 1;
      }
      for (std::int64_t seed = 0; seed < 128; ++seed) {
        LegacyRandom rs(seed);
        auto q = ps::breaking_position(rs, {0, 0, 0}, {0, 0, -1}, boxes);
        if (!q || (*q)[1] > height) { std::cerr << "crumb above shape\n"; return 1; }
      }
    }
  }

  // Destroyed slab uses its shape and particle density.
  {
    std::vector<std::pair<std::array<double, 3>, std::array<double, 3>>> burst;
    const std::array<std::array<double, 6>, 1> boxes{{{0.0, 0.0, 0.0, 1.0, 0.5, 1.0}}};
    ps::destroy_positions({0, 0, 0}, boxes, [&](std::array<double, 3> p, std::array<double, 3> v) { burst.push_back({p, v}); });
    if (burst.size() != 32) { std::cerr << "slab count\n"; return 1; }
    for (const auto& [p, v] : burst) { (void)v; if (p[1] >= 0.5) { std::cerr << "slab y\n"; return 1; } }
    const auto& first = burst.front();
    if (!approx_d(first.first[0], 0.125) || !approx_d(first.first[1], 0.125) || !approx_d(first.first[2], 0.125) ||
        !approx_d(first.second[0], -0.375) || !approx_d(first.second[1], -0.25) || !approx_d(first.second[2], -0.375)) {
      std::cerr << "slab first\n"; return 1;
    }
  }

  // Empty outline emits no terrain particles or random draws.
  {
    LegacyRandom r(1);
    auto p = ps::breaking_position(r, {0, 0, 0}, {0, 1, 0}, {});
    if (p.has_value()) { std::cerr << "empty breaking\n"; return 1; }
    if (r.next_long() != LegacyRandom(1).next_long()) { std::cerr << "empty draw\n"; return 1; }
    bool emitted = false;
    ps::destroy_positions({0, 0, 0}, {}, [&](std::array<double, 3>, std::array<double, 3>) { emitted = true; });
    if (emitted) { std::cerr << "empty destroy\n"; return 1; }
  }

  // Every hit face consumes three position draws.
  {
    const std::array<std::array<double, 6>, 1> boxes{{{0.25, 0.0, 0.25, 0.75, 0.5, 0.75}}};
    const std::array<std::array<std::int32_t, 3>, 6> faces = {{
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1},
    }};
    for (const auto& face : faces) {
      LegacyRandom random(42);
      auto p = ps::breaking_position(random, {0, 0, 0}, face, boxes);
      if (!p) { std::cerr << "face missing\n"; return 1; }
      int axis = face[0] != 0 ? 0 : (face[1] != 0 ? 1 : 2);
      double expected = face[axis] < 0 ? boxes[0][axis] - static_cast<double>(0.1f)
                                       : boxes[0][axis + 3] + static_cast<double>(0.1f);
      if (!approx_d((*p)[axis], expected)) { std::cerr << "face pos\n"; return 1; }
      LegacyRandom reference(42);
      reference.next_double(); reference.next_double(); reference.next_double();
      if (random.next_long() != reference.next_long()) { std::cerr << "face draws\n"; return 1; }
    }
  }

  // Multipart destroy burst uses each box and caps widths.
  {
    const std::array<std::array<double, 6>, 2> boxes{{
        {0.0, 0.0, 0.0, 1.0, 0.5, 1.0},
        {0.0, 0.5, 0.5, 1.0, 1.0, 1.0},
    }};
    std::vector<std::pair<std::array<double, 3>, std::array<double, 3>>> burst;
    ps::destroy_positions({0, 0, 0}, boxes, [&](std::array<double, 3> p, std::array<double, 3> v) { burst.push_back({p, v}); });
    if (burst.size() != 48) { std::cerr << "multipart count\n"; return 1; }
    if (!approx_d(burst[32].first[0], 0.125) || !approx_d(burst[32].first[1], 0.625) || !approx_d(burst[32].first[2], 0.625)) {
      std::cerr << "multipart first of second\n"; return 1;
    }
    std::vector<std::array<double, 3>> tall;
    const std::array<std::array<double, 6>, 1> tall_box{{{0.0, 0.0, 0.0, 1.0, 1.5, 1.0}}};
    ps::destroy_positions({0, 0, 0}, tall_box, [&](std::array<double, 3> p, std::array<double, 3>) { tall.push_back(p); });
    if (tall.size() != 64) { std::cerr << "tall count\n"; return 1; }
    for (const auto& p : tall) if (p[1] >= 1.0) { std::cerr << "tall y\n"; return 1; }
  }

  // pick_random_particle_spawn_point: deterministic for fixed seed.
  {
    LegacyRandom a(123);
    LegacyRandom b(123);
    auto pa = ps::pick_random_particle_spawn_point(a, {10, 64, -2});
    auto pb = ps::pick_random_particle_spawn_point(b, {10, 64, -2});
    for (int i = 0; i < 3; ++i) if (!approx_d(pa[i], pb[i])) { std::cerr << "pick_random\n"; return 1; }
    if (!approx_d(pa[1], 64.5 - 0.25)) { std::cerr << "pick_random y\n"; return 1; }
  }

  std::cout << "ok\n";
  return 0;
}

