#include "facile/renderer/item_render.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

using facile::renderer::item_render::Foil;
using facile::renderer::item_render::Glint;
using facile::renderer::item_render::GlintFrame;
using facile::renderer::item_render::Mat4f;
using facile::renderer::item_render::cluster_poses_with_depth;
using facile::renderer::item_render::item_spin;
using facile::renderer::item_render::rendered_amount;

bool check(bool condition, const char* what) {
  if (!condition) std::cerr << "failed: " << what << '\n';
  return condition;
}

bool near(float a, float b, float eps = 1.0e-6F) { return std::abs(a - b) <= eps; }

std::uint32_t fbits(float f) {
  std::uint32_t b = 0;
  static_assert(sizeof(float) == sizeof(std::uint32_t));
  std::memcpy(&b, &f, sizeof(b));
  return b;
}

Mat4f mat_from_bits(const std::array<std::uint32_t, 16>& bits) {
  Mat4f out;
  for (std::size_t i = 0; i < 16; ++i) {
    std::memcpy(&out.m[i], &bits[i], sizeof(float));
  }
  return out;
}

Mat4f translation_from_bits(std::array<std::uint32_t, 3> p) {
  return Mat4f::translation(
      [&]() { float f; std::memcpy(&f, &p[0], 4); return f; }(),
      [&]() { float f; std::memcpy(&f, &p[1], 4); return f; }(),
      [&]() { float f; std::memcpy(&f, &p[2], 4); return f; }());
}

}  // namespace

int main() {
  bool ok = true;

  // Mirrors Rust rendered_amounts_follow_the_count_bands.
  {
    const std::array<std::uint32_t, 10> counts{0, 1, 2, 16, 17, 32, 33, 48, 49, 64};
    const std::array<std::uint32_t, 10> expected{1, 1, 2, 2, 3, 3, 4, 4, 5, 5};
    for (std::size_t i = 0; i < counts.size(); ++i) {
      ok &= check(rendered_amount(counts[i]) == expected[i], "rendered_amount bands");
    }
  }

  // Mirrors Rust stack_copy_positions_keep_the_flat_and_solid_random_sequences.
  {
    struct Case {
      float depth;
      std::array<std::array<std::uint32_t, 3>, 3> expected;
    };
    const std::array<Case, 2> cases{{
        {0.03125F,
         {{{0u, 0u, 3175088128u}, {1024310737u, 1017789485u, 0u}, {1025054461u, 3180766298u, 1027604480u}}}},
        {0.25F,
         {{{0u, 0u, 0u}, {1032699345u, 1026178093u, 1033443069u}, {3189154906u, 3174720933u, 3141056154u}}}},
    }};
    for (const auto& c : cases) {
      const auto copies = cluster_poses_with_depth(Mat4f::identity(), 3, 7, c.depth);
      ok &= check(copies.size() == c.expected.size(), "cluster pose count");
      for (std::size_t i = 0; i < copies.size(); ++i) {
        const Mat4f expected = translation_from_bits(c.expected[i]);
        ok &= check(copies[i].bits() == expected.bits(), "cluster pose bits");
      }
    }
    ok &= check(cluster_poses_with_depth(Mat4f::identity(), 0, 7, 0.25F).empty(),
                "cluster pose zero amount");
  }

  // Mirrors Rust a_frame_glint_is_shared_by_every_item.
  {
    const GlintFrame frame{123456.0F, 0.5F, 0.75F, true};
    const auto world = frame.glint(0.5F);
    ok &= check(world.has_value(), "glint present");
    if (world) {
      ok &= check(world->speed == 0.5F && world->alpha == 0.75F && world->millis == 123456.0F,
                  "glint frame values");
      ok &= check(world->scale == 0.5F, "glint scale");
    }
    std::array<float, 2> first{};
    for (int i = 0; i < 1000; ++i) {
      const auto uv = frame.glint(0.5F)->uv({0.25F, 0.75F});
      if (i == 0) first = uv;
      ok &= check(uv[0] == first[0] && uv[1] == first[1], "glint uv stable");
    }
    ok &= check(frame.scroll_ticks() == Glint::scroll_ticks(123456.0F, 0.5F),
                "glint scroll_ticks delegates");
    // 123456 ms * 0.5 * 8 = 493824 ticks, modulo 330000.
    ok &= check(frame.scroll_ticks() == 163824.0F, "glint scroll_ticks value");

    GlintFrame missing = frame;
    missing.sprite = false;
    ok &= check(!missing.glint(0.5F).has_value(), "missing glint sprite");
    ok &= check(missing.scroll_ticks() == frame.scroll_ticks(), "missing sprite scroll_ticks");
  }

  ok &= check(near(item_spin(40.0F, 0.25F), 2.25F), "item spin");
  ok &= check(static_cast<int>(Foil::None) == 0 && static_cast<int>(Foil::Standard) == 1 &&
                  static_cast<int>(Foil::Special) == 2,
              "foil enum values");

  if (!ok) return 1;
  std::cout << "ok\n";
  return 0;
}
