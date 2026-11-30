#pragma once

// Deterministic CPU culling helpers, ported from
// crates/horizon-client-render/src/gfx/cull.rs.

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>

namespace facile::core::gfx_cull {

inline constexpr std::array<std::array<float, 3>, 2> kSectionBox = {{{{-1.0f, -1.0f, -1.0f}},
                                                                       {{17.0f, 17.0f, 17.0f}}}};
inline constexpr std::uint32_t kTile = 1u << 31;
inline constexpr std::uint32_t kRetest = 8u;
inline constexpr float kMinShare = 0.1f;
inline constexpr std::uint32_t kProbe = 64u;
inline constexpr std::size_t kTiledMinSections = 1600u;
inline constexpr float kBig = 0.25f;

enum class DepthTest : std::uint8_t {
  Early,
  InShader,
};

struct Bounds {
  std::array<float, 3> low{};
  std::array<float, 3> high{};
};

inline std::array<std::array<float, 3>, 2> section_box(std::optional<Bounds> bounds) {
  if (!bounds.has_value()) return kSectionBox;
  constexpr float kBoundsPad = 1.0f / 4096.0f;
  const float pad = 1.0f - kBoundsPad;
  return {{{bounds->low[0] - pad, bounds->low[1] - pad, bounds->low[2] - pad},
           {bounds->high[0] + pad, bounds->high[1] + pad, bounds->high[2] + pad}}};
}

struct GateResult {
  bool culls = false;
  bool probe = false;
  bool operator==(const GateResult&) const = default;
};

inline GateResult gate(float share, std::uint32_t stamp) {
  const bool probe = share < kMinShare;
  const bool culls = !probe || (stamp % kProbe == 0u);
  return {culls, probe};
}

}  // namespace facile::core::gfx_cull
