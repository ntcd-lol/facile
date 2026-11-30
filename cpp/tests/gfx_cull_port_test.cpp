#include "facile/core/gfx_cull.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <vector>

using facile::core::gfx_cull::DepthTest;
using facile::core::gfx_cull::GateResult;
using facile::core::gfx_cull::gate;
using facile::core::gfx_cull::kBig;
using facile::core::gfx_cull::kMinShare;
using facile::core::gfx_cull::kProbe;
using facile::core::gfx_cull::kRetest;
using facile::core::gfx_cull::kSectionBox;
using facile::core::gfx_cull::kTile;
using facile::core::gfx_cull::kTiledMinSections;
using facile::core::gfx_cull::section_box;

namespace {

bool check(bool ok, const char* name) {
  if (!ok) std::cerr << "FAIL: " << name << "\n";
  return ok;
}

}  // namespace

int main() {
  bool ok = true;

  ok &= check(kTile == (1u << 31), "TILE bit");
  ok &= check(kRetest == 8u, "RETEST");
  ok &= check(std::abs(kMinShare - 0.1f) < 1e-6f, "MIN_SHARE");
  ok &= check(kProbe == 64u, "PROBE");
  ok &= check(kTiledMinSections == 1600u, "TILED_MIN_SECTIONS");
  ok &= check(std::abs(kBig - 0.25f) < 1e-6f, "BIG");
  ok &= check(kSectionBox[0][0] == -1.0f && kSectionBox[0][1] == -1.0f && kSectionBox[0][2] == -1.0f,
              "SECTION_BOX low");
  ok &= check(kSectionBox[1][0] == 17.0f && kSectionBox[1][1] == 17.0f && kSectionBox[1][2] == 17.0f,
              "SECTION_BOX high");

  // gate(share, stamp): cull while enough hidden, else probe every PROBE frames.
  ok &= check(gate(kMinShare, 3) == GateResult{true, false}, "gate at threshold");
  ok &= check(gate(kMinShare / 2.0f, 3) == GateResult{false, true}, "gate below threshold");
  ok &= check(gate(kMinShare / 2.0f, kProbe) == GateResult{true, true}, "gate probe frame");

  // section_box: without bounds returns SECTION_BOX; with bounds grows by 1 - BOUNDS_PAD.
  ok &= check(section_box(std::nullopt) == kSectionBox, "section_box default");
  {
    facile::core::gfx_cull::Bounds b{{0.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 16.0f}};
    auto got = section_box(b);
    const float pad = 1.0f - 1.0f / 4096.0f;
    ok &= check(std::abs(got[0][0] - (-pad)) < 1e-6f, "section_box low x");
    ok &= check(std::abs(got[1][0] - (16.0f + pad)) < 1e-6f, "section_box high x");
  }

  // Packed box corners from cull.wgsl/gpu_occlusion.wgsl: 12 triangles, CCW outside.
  {
    const std::vector<std::uint32_t> expected = {0, 6, 2, 0, 4, 6, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4,
                                                 2, 7, 3, 2, 6, 7, 0, 3, 1, 0, 2, 3, 4, 5, 7, 4, 7, 6};
    // Same packed words as in the WGSL.
    const std::array<std::uint32_t, 5> words = {0x31640260u, 0x05105717u, 0x76237245u, 0x54320130u, 0x00006747u};
    std::vector<std::uint32_t> got;
    for (std::size_t v = 0; v < 36; ++v) {
      got.push_back((words[v / 8] >> ((v % 8) * 4u)) & 0xfu);
    }
    ok &= check(got == expected, "packed box corners");
  }

  ok &= check(static_cast<int>(DepthTest::Early) != static_cast<int>(DepthTest::InShader), "DepthTest enum");

  if (ok) {
    std::cout << "ok\n";
    return 0;
  }
  return 1;
}
