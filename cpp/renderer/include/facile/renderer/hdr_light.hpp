#pragma once

// Deterministic parity contract for Horizon's HDR light shader
// (crates/horizon-client-render/src/hdr_light.wgsl) and the Rust code that feeds
// it (crates/horizon-client-render/src/gfx/linear_blend.rs).
//
// This module is pure data/functions: no Vulkan device, no window. It captures
// the shader override defaults, frame-storage constants, and the WGSL contract
// verbatim so facile's Vulkan renderer can mirror Rust behavior without guessing.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <vulkan/vulkan.h>

namespace facile::renderer::hdr_light {

// --- Shader override defaults (hdr_light.wgsl) --------------------------------
// WGSL: `override HDR_WRITE_LIGHT: bool = false;`
inline constexpr bool kHdrWriteLightDefault = false;
// WGSL: `override FRAME_LINEAR: bool = false;`
inline constexpr bool kFrameLinearDefault = false;

// The float frame format that carries HDR/light data. Rust: gfx::LINEAR_FRAME
// = wgpu::TextureFormat::Rgba16Float.
inline constexpr VkFormat kLinearFrameFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

// --- linear_blend.rs contract -------------------------------------------------

// Whether a frame of `format` stores linear light for a 0.2 pack that asks for
// it (`linear`): only the float frame. Mirrors gfx::linear_blend::stores_linear.
[[nodiscard]] constexpr bool stores_linear(bool linear, VkFormat format) noexcept {
  return linear && format == kLinearFrameFormat;
}

// A shader override constant as (name, value). Vulkan specialization constants
// and WGSL override constants carry the same numeric value.
struct OverrideConstant {
  std::string_view name;
  double value;
};

// The constants of a pipeline of Horizon's that draws into the world's frame of
// `format`: light written, not marked, on the float frame; and decoded where the
// frame holds linear light (`linear`). Mirrors gfx::linear_blend::frame_constants.
[[nodiscard]] constexpr std::array<OverrideConstant, 2>
frame_constants(VkFormat format, bool linear) noexcept {
  return {{
      {"HDR_WRITE_LIGHT", format == kLinearFrameFormat ? 1.0 : 0.0},
      {"FRAME_LINEAR", linear ? 1.0 : 0.0},
  }};
}

struct LinearColor {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
  double a = 1.0;
};

// The world's clear colour, given in vanilla's gamma, as a frame that holds
// linear light (`linear`) stores it. Mirrors gfx::linear_blend::stored_clear.
[[nodiscard]] inline LinearColor stored_clear(LinearColor color, bool linear) noexcept {
  if (!linear) return color;
  const auto decode = [](double v) { return std::pow(std::max(v, 0.0), 2.2); };
  return {decode(color.r), decode(color.g), decode(color.b), color.a};
}

// --- hdr_light.wgsl function contract -----------------------------------------
// These C++ functions mirror the WGSL formulas exactly for deterministic parity
// tests. They operate on float/double host values, not GPU shaders.

struct Vec3 {
  float r = 0.0F;
  float g = 0.0F;
  float b = 0.0F;
};

struct Vec4 {
  float r = 0.0F;
  float g = 0.0F;
  float b = 0.0F;
  float a = 1.0F;
};

struct Lit {
  Vec3 light{};
  bool lifted = false;
};

[[nodiscard]] inline float saturate(float v) noexcept {
  return std::clamp(v, 0.0F, 1.0F);
}

[[nodiscard]] inline Vec3 max3(Vec3 v, float s) noexcept {
  return {std::max(v.r, s), std::max(v.g, s), std::max(v.b, s)};
}

[[nodiscard]] inline Vec3 min3(Vec3 v, float s) noexcept {
  return {std::min(v.r, s), std::min(v.g, s), std::min(v.b, s)};
}

[[nodiscard]] inline Vec3 pow3(Vec3 v, float e) noexcept {
  return {std::pow(std::max(v.r, 0.0F), e), std::pow(std::max(v.g, 0.0F), e),
          std::pow(std::max(v.b, 0.0F), e)};
}

[[nodiscard]] inline Vec3 mul3(Vec3 v, float s) noexcept {
  return {v.r * s, v.g * s, v.b * s};
}

[[nodiscard]] inline Vec3 mul3(Vec3 a, Vec3 b) noexcept {
  return {a.r * b.r, a.g * b.g, a.b * b.b};
}

[[nodiscard]] inline float max_component(Vec3 v) noexcept {
  return std::max(v.r, std::max(v.g, v.b));
}

// WGSL: frame_stored - what the frame stores of `c`, a colour in vanilla's
// gamma: `c`, or its light (vanilla's 2.2 power) where the frame holds linear
// light.
[[nodiscard]] inline Vec4 frame_stored(Vec4 c, bool frame_linear) noexcept {
  if (frame_linear) {
    const Vec3 rgb = pow3({c.r, c.g, c.b}, 2.2F);
    return {rgb.r, rgb.g, rgb.b, c.a};
  }
  return c;
}

// WGSL: frame_gamma - `frame_stored` undone: the stored colour in vanilla's gamma.
[[nodiscard]] inline Vec4 frame_gamma(Vec4 c, bool frame_linear) noexcept {
  if (frame_linear) {
    const Vec3 rgb = pow3({c.r, c.g, c.b}, 1.0F / 2.2F);
    return {rgb.r, rgb.g, rgb.b, c.a};
  }
  return c;
}

// WGSL: hdr_quantized_mark - marks are decoded at the precision of the original
// 8-bit frame, even in a float target. WGSL round() is round-half-to-even.
[[nodiscard]] inline float hdr_quantized_mark(float mark) noexcept {
  return std::nearbyint(saturate(mark) * 255.0F) / 255.0F;
}

// WGSL: hdr_mark_light - the light of colour `f` under the world's mark `a`
// (hdr_mark) where the world `shows`, else clipped at white; and whether a light
// source lifted it. `eased` eases into the peak itself for the last pass.
[[nodiscard]] inline Lit hdr_mark_light(Vec3 f, float a, bool shows, bool eased, Vec4 settings,
                                        Vec4 lifts) noexcept {
  bool lifted = false;
  // Light over 1 (a float frame's) shows only where the world does and carries
  // no mark (alpha 1), up to the peak: light written as light. Marked pixels
  // clip at white before their lift, as on a unorm frame.
  const Vec3 c = (shows && a == 1.0F) ? f : min3(f, 1.0F);
  // Gamma 2.2, as SDR displays and the compositors' SDR paths decode it.
  Vec3 light = pow3(c, 2.2F);
  // HDR lighting: alpha between 0.76 and 1 is how much of it the surface gets.
  if (shows && a >= 0.75F && a < 1.0F) {
    const float top = max_component(light);
    const float gain = 1.0F + (settings.g - 1.0F) * (1.0F - a) / 0.24F;
    const float v = top * gain;
    const float knee = std::max(0.6F * settings.r, 1.0F);
    float out = v;
    if (eased && v > knee && settings.r > knee) {
      out = knee + (settings.r - knee) * (1.0F - std::exp(-(v - knee) / (settings.r - knee)));
    }
    const float scale = (eased && v > knee) ? (out / std::max(top, 1e-4F)) : gain;
    light = mul3(light, scale);
  }
  // The world's alpha is below 0.75 on light sources, the sun and the moon:
  // its band of 0.175 is the tier, the lower the brighter, and where in the band
  // how much (hdr_mark).
  if (shows && a < 0.75F) {
    const std::uint32_t band =
        static_cast<std::uint32_t>(std::clamp(std::floor((a + 0.005F) / 0.175F), 0.0F, 3.0F));
    const std::uint32_t tier = 3u - band;
    const float lift =
        1.0F - std::clamp((a - 0.175F * static_cast<float>(band)) / 0.165F, 0.0F, 1.0F);
    if (lift > 0.0F) {
      const float top = max_component(light);
      const float lift_table[4] = {lifts.r, lifts.g, lifts.b, lifts.a};
    const float lift_value = lift_table[tier];
      float gain = 1.0F + lift_value * lift;
      if (eased) {
        gain = std::min(gain, settings.r / std::max(top, 1e-4F));
      }
      light = mul3(light, std::max(gain, 1.0F));
      lifted = true;
    }
  }
  // HORIZON_HDR_DEBUG=1: what isn't lifted turns grey, what is keeps its
  // colour with a magenta tint.
  if (settings.a > 0.5F && settings.b > 0.5F) {
    if (lifted) {
      light = mul3(light, {1.0F, 0.6F, 1.0F});
    } else {
      const float grey = light.r * 0.2126F + light.g * 0.7152F + light.b * 0.0722F;
      light = {grey, grey, grey};
    }
  }
  if (eased) {
    light = min3(light, settings.r);
  }
  return {light, lifted};
}

// WGSL: hdr_written - the world's writers' light, from the tiers' `gains`
// (Hdr::draw_params): the same on every display; the tone curve fits it to the
// display afterwards (fs_tonemap).
[[nodiscard]] inline Vec3 hdr_written(Vec3 color, float mark, Vec4 settings, Vec4 gains) noexcept {
  const Vec4 lifts = {gains.r - 1.0F, gains.g - 1.0F, gains.b - 1.0F, gains.a - 1.0F};
  const Lit lit = hdr_mark_light(max3(color, 0.0F), hdr_quantized_mark(mark), settings.b > 0.5F,
                                 false, settings, lifts);
  return pow3(lit.light, 1.0F / 2.2F);
}

// --- WGSL contract source -----------------------------------------------------
// Verbatim copy of crates/horizon-client-render/src/hdr_light.wgsl. Tests assert
// this contains the key contract tokens so drift is caught deterministically.
inline constexpr std::string_view kHdrLightWgsl = R"wgsl(override HDR_WRITE_LIGHT: bool = false;
// The frame holds linear light: a shader API 0.2 pack's `[frame] blend = "linear"`.
override FRAME_LINEAR: bool = false;

// What the frame stores of `c`, a colour in vanilla's gamma: `c`, or its light (vanilla's 2.2
// power) where the frame holds linear light, so what blends over it mixes as light does.
fn frame_stored(c: vec4<f32>) -> vec4<f32> {
    if FRAME_LINEAR {
        return vec4(pow(max(c.rgb, vec3(0.0)), vec3(2.2)), c.a);
    }
    return c;
}
// `frame_stored` undone: the stored colour `c` in vanilla's gamma.
fn frame_gamma(c: vec4<f32>) -> vec4<f32> {
    if FRAME_LINEAR {
        return vec4(pow(max(c.rgb, vec3(0.0)), vec3(1.0 / 2.2)), c.a);
    }
    return c;
}

// The light of colour `f` under the world's mark `a` (the alpha the world left, hdr_mark) where
// the world `shows`, else the colour clipped at white; and whether a light source lifted it.
// `eased` for the last pass, which eases it into the peak itself; the layered frame leaves that
// to the tone curve (fs_tonemap).
struct Lit {
    light: vec3<f32>,
    lifted: bool,
};

// `lifts`, per tier: how much its fully lifted pixels gain over their own light (their gain - 1).
fn hdr_mark_light(f: vec3<f32>, a: f32, shows: bool, eased: bool, settings: vec4<f32>, lifts: vec4<f32>) -> Lit {
    var lifted = false;
    // Light over 1 (a float frame's) shows only where the world does and carries
    // no mark (alpha 1), up to the peak: light written as light. Marked pixels clip
    // at white before their lift, as on a unorm frame, so light sources, the sun and
    // HDR lighting look as they do there; so do the HUD, menus and HDR Lighting off.
    let c = select(min(f, vec3(1.0)), f, shows && a == 1.0);
    // Gamma 2.2, as SDR displays and the compositors' SDR paths decode it.
    var light = pow(c, vec3(2.2));
    // HDR lighting: alpha between 0.76 and 1 is how much of it the surface gets. Vanilla's
    // light is albedo times lightmap, so this is the lightmap going past 1. It eases into the
    // peak from 60% of it, so bright textures keep their detail. Unmarked light (alpha 1)
    // gets no gain and no knee: the clamp to the peak below is all it needs here.
    if shows && a >= 0.75 && a < 1.0 {
        let top = max(light.r, max(light.g, light.b));
        let gain = 1.0 + (settings.y - 1.0) * (1.0 - a) / 0.24;
        let v = top * gain;
        let knee = max(0.6 * settings.x, 1.0);
        var out = v;
        if eased && v > knee && settings.x > knee {
            out = knee + (settings.x - knee) * (1.0 - exp(-(v - knee) / (settings.x - knee)));
        }
        light *= select(gain, out / max(top, 1e-4), eased && v > knee);
    }
    // The world's alpha is below 0.75 on light sources, the sun and the moon
    // (terrain.wgsl, entity.wgsl): its band of 0.175 is the tier, the lower the
    // brighter, and where in the band how much (hdr_mark).
    if shows && a < 0.75 {
        let band = u32(clamp(floor((a + 0.005) / 0.175), 0.0, 3.0));
        let tier = 3u - band;
        let lift = 1.0 - clamp((a - 0.175 * f32(band)) / 0.165, 0.0, 1.0);
        if lift > 0.0 {
            let top = max(light.r, max(light.g, light.b));
            var gain = 1.0 + lifts[tier] * lift;
            if eased {
                gain = min(gain, settings.x / max(top, 1e-4));
            }
            light *= max(gain, 1.0);
            lifted = true;
        }
    }
    // HORIZON_HDR_DEBUG=1: what isn't lifted turns grey, what is keeps its
    // colour with a magenta tint, so a lift shows on any colour.
    if settings.w > 0.5 && settings.z > 0.5 {
        if lifted {
            light *= vec3(1.0, 0.6, 1.0);
        } else {
            light = vec3(dot(light, vec3(0.2126, 0.7152, 0.0722)));
        }
    }
    if eased {
        light = min(light, vec3(settings.x));
    }
    return Lit(light, lifted);
}

// Marks are decoded at the precision of the original 8-bit frame, even in a float target.
fn hdr_quantized_mark(mark: f32) -> f32 {
    return round(saturate(mark) * 255.0) / 255.0;
}

// The world's writers' light, from the tiers' `gains` (Hdr::draw_params): the same on every
// display; the tone curve fits it to the display afterwards (fs_tonemap).
fn hdr_written(color: vec3<f32>, mark: f32, settings: vec4<f32>, gains: vec4<f32>) -> vec3<f32> {
    return pow(hdr_mark_light(max(color, vec3(0.0)), hdr_quantized_mark(mark), settings.z > 0.5, false, settings, gains - vec4(1.0)).light, vec3(1.0 / 2.2));
}
)wgsl";
} // namespace facile::renderer::hdr_light
