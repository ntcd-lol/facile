#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <utility>

#include <vulkan/vulkan.h>

namespace facile::renderer {

// A shader API 0.2 pack's `[frame] blend = "linear"` (docs/design/hdr-linear-light.md, How the
// frame stores the picture): its float frame holds linear light instead of vanilla's gamma, so
// glass, water and smoke blend as light does. The pack's material, sky and weather stages store
// their results as they are. Horizon's own draws into the frame decode theirs at the end of
// their shaders (hdr_light.wgsl's `frame_stored`), so a solid surface looks as under `"gamma"`.
// What the pack reads of the frame (`scene_color`, `opaque_color`, the water mirror) is copied
// as it is instead of decoded. The tonemap encodes the picture into gamma again, so the hand,
// the camera overlays, the HUD, the screenshots and HDR output see the same either way.

inline constexpr VkFormat kLinearFrameFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

struct LinearBlendColor {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
  double a = 0.0;

  [[nodiscard]] friend bool operator==(const LinearBlendColor&, const LinearBlendColor&) = default;
};

using FrameConstant = std::pair<std::string_view, double>;

// Whether a frame of `format` stores linear light for a 0.2 pack that asks for it (`linear`,
// `FrameRequest::linear_blend`): only the float frame. Where the device can't draw that, the
// 0.2 pack runs on the 8-bit frame, which keeps vanilla's gamma, as `"gamma"` does: eight bits
// of linear light would band in the darks.
[[nodiscard]] inline bool stores_linear(bool linear, VkFormat format) {
  return linear && format == kLinearFrameFormat;
}

// The constants of a pipeline of Horizon's that draws into the world's frame of `format`
// (hdr_light.wgsl): light written, not marked, on the float frame; and decoded where the
// frame holds linear light (`linear`).
[[nodiscard]] inline std::array<FrameConstant, 2> frame_constants(VkFormat format, bool linear) {
  return {
      FrameConstant{"HDR_WRITE_LIGHT",
                    static_cast<double>(static_cast<std::uint8_t>(format == kLinearFrameFormat))},
      FrameConstant{"FRAME_LINEAR", static_cast<double>(static_cast<std::uint8_t>(linear))},
  };
}

// The world's clear colour, given in vanilla's gamma, as a frame that holds linear light
// (`linear`) stores it.
[[nodiscard]] inline LinearBlendColor stored_clear(LinearBlendColor color, bool linear) {
  if (!linear) {
    return color;
  }
  const auto decode = [](double v) { return std::pow(std::max(0.0, v), 2.2); };
  return LinearBlendColor{
      decode(color.r),
      decode(color.g),
      decode(color.b),
      color.a,
  };
}

} // namespace facile::renderer
