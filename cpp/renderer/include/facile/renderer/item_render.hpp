#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>
#include <cstring>

#include "facile/core/random.hpp"

namespace facile::renderer::item_render {

// Which glint render type a quad uses. Mirrors Rust item_render::Foil.
enum class Foil : std::uint8_t {
  None = 0,
  Standard = 1,
  Special = 2,
};

// TextureTransform.setupGlintTexturing inputs. Mirrors Rust item_render::Glint.
struct Glint {
  float speed = 0.0F;   // options.glintSpeed, vanilla default 0.5
  float alpha = 0.0F;   // options.glintStrength, vanilla default 0.75
  float millis = 0.0F;  // Util.getMillis()
  float scale = 0.0F;   // 8.0 GUI, 0.5 world, 0.16 armour

  // Util.getMillis() * glintSpeed * 8.0 as vanilla's long.
  [[nodiscard]] static std::int64_t ticks(float millis, float speed) {
    return static_cast<std::int64_t>(static_cast<double>(millis) * static_cast<double>(speed) * 8.0);
  }

  // Scroll clock modulo the common period of both offsets (110000 and 30000 divide 330000).
  [[nodiscard]] static float scroll_ticks(float millis, float speed) {
    return static_cast<float>(ticks(millis, speed) % 330000LL);
  }

  // TextureTransform.setupGlintTexturing(scale) applied to model UV.
  [[nodiscard]] std::array<float, 2> uv(std::array<float, 2> model) const {
    const std::int64_t t = ticks(millis, speed);
    const float offset0 = static_cast<float>(t % 110000LL) / 110000.0F;
    const float offset1 = static_cast<float>(t % 30000LL) / 30000.0F;
    constexpr float kPi = 3.14159265358979323846F;
    const float angle = kPi / 18.0F;
    const float sin_a = std::sin(angle);
    const float cos_a = std::cos(angle);
    return {
        model[0] * scale * cos_a - model[1] * scale * sin_a - offset0,
        model[0] * scale * sin_a + model[1] * scale * cos_a + offset1,
    };
  }
};

// Per-frame glint inputs. Mirrors Rust item_render::GlintFrame.
struct GlintFrame {
  float millis = 0.0F;
  float speed = 0.0F;
  float alpha = 0.0F;
  bool sprite = false;

  [[nodiscard]] std::optional<Glint> glint(float scale) const {
    if (!sprite) return std::nullopt;
    return Glint{speed, alpha, millis, scale};
  }

  [[nodiscard]] float scroll_ticks() const { return Glint::scroll_ticks(millis, speed); }
};

// ItemEntity.getSpin.
[[nodiscard]] inline float item_spin(float age_in_ticks, float bob_offset) {
  return age_in_ticks / 20.0F + bob_offset;
}

// ItemClusterRenderState.getRenderedAmount.
[[nodiscard]] inline std::uint32_t rendered_amount(std::uint32_t count) {
  if (count <= 1) return 1;
  if (count <= 16) return 2;
  if (count <= 32) return 3;
  if (count <= 48) return 4;
  return 5;
}

// Minimal column-major 4x4 float matrix for deterministic cluster pose parity.
struct Mat4f {
  std::array<float, 16> m{};  // column-major, like glam

  static Mat4f identity() {
    Mat4f out;
    out.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return out;
  }

  static Mat4f translation(float x, float y, float z) {
    Mat4f out = identity();
    out.m[12] = x;
    out.m[13] = y;
    out.m[14] = z;
    return out;
  }

  [[nodiscard]] std::array<std::uint32_t, 16> bits() const {
    std::array<std::uint32_t, 16> out{};
    for (std::size_t i = 0; i < 16; ++i) {
      static_assert(sizeof(float) == sizeof(std::uint32_t));
      std::uint32_t b = 0;
      std::memcpy(&b, &m[i], sizeof(b));
      out[i] = b;
    }
    return out;
  }
};

[[nodiscard]] inline Mat4f mul(const Mat4f& a, const Mat4f& b) {
  Mat4f out;
  for (int col = 0; col < 4; ++col) {
    for (int row = 0; row < 4; ++row) {
      float sum = 0.0F;
      for (int k = 0; k < 4; ++k) {
        sum += a.m[k * 4 + row] * b.m[col * 4 + k];
      }
      out.m[col * 4 + row] = sum;
    }
  }
  return out;
}

// ItemEntityRenderer.submitMultipleFromCount depth branch. Deterministic given seed/depth.
[[nodiscard]] inline std::vector<Mat4f> cluster_poses_with_depth(const Mat4f& pose,
                                                                 std::uint32_t amount,
                                                                 std::int64_t seed,
                                                                 float depth) {
  std::vector<Mat4f> out;
  if (amount == 0) return out;
  facile::core::LegacyRandom random(seed);
  auto next = [&random]() { return random.next_float() * 2.0F - 1.0F; };
  if (depth > 0.0625F) {
    out.push_back(pose);
    for (std::uint32_t i = 1; i < amount; ++i) {
      const float x = next() * 0.15F;
      const float y = next() * 0.15F;
      const float z = next() * 0.15F;
      out.push_back(mul(pose, Mat4f::translation(x, y, z)));
    }
  } else {
    const float offset = depth * 1.5F;
    Mat4f p = mul(pose, Mat4f::translation(0.0F, 0.0F, -(offset * static_cast<float>(amount - 1) / 2.0F)));
    out.push_back(p);
    p = mul(p, Mat4f::translation(0.0F, 0.0F, offset));
    for (std::uint32_t i = 1; i < amount; ++i) {
      const float x = next() * 0.15F * 0.5F;
      const float y = next() * 0.15F * 0.5F;
      out.push_back(mul(p, Mat4f::translation(x, y, 0.0F)));
      p = mul(p, Mat4f::translation(0.0F, 0.0F, offset));
    }
  }
  return out;
}

}  // namespace facile::renderer::item_render

