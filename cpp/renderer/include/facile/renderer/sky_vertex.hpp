#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace facile::renderer {

// Entity/item/effect vertex layout used by sky/cloud parity math
// (`crate::mesher::Vertex`).
struct SkyVertex {
  float pos[3]{};
  float uv[2]{};
  std::uint32_t layer = 0;
  std::uint32_t color = 0;
  std::uint32_t light = 0;
  std::int8_t normal[4]{};
  float glint_uv[2]{};

  friend bool operator==(const SkyVertex&, const SkyVertex&) = default;
};

static_assert(sizeof(SkyVertex) == 44);
static_assert(offsetof(SkyVertex, pos) == 0);
static_assert(offsetof(SkyVertex, uv) == 12);
static_assert(offsetof(SkyVertex, layer) == 20);
static_assert(offsetof(SkyVertex, color) == 24);
static_assert(offsetof(SkyVertex, light) == 28);
static_assert(offsetof(SkyVertex, normal) == 32);
static_assert(offsetof(SkyVertex, glint_uv) == 36);

} // namespace facile::renderer
