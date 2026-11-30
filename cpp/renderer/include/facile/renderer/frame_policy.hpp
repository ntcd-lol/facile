#pragma once

#include <cstdint>

namespace facile::renderer {

// Texture formats used by renderer frame policy decisions. Values model the
// deterministic CPU-side choices from Horizon's gfx frame policy; they are not
// tied to a graphics API enum.
enum class TextureFormat : std::uint8_t {
  Bgra8Unorm = 0,
  Bgra8UnormSrgb = 1,
  Rgba8Unorm = 2,
  Rgba8UnormSrgb = 3,
  R8Unorm = 4,
  Rgba16Unorm = 5,
  Rgba16Float = 6,
  Rgb10a2Unorm = 7,
};

// The 16-bit frame HDR output draws into where it can. Unorm clips at white
// after every pass as the 8-bit frame does.
inline constexpr TextureFormat WIDE_FRAME = TextureFormat::Rgba16Unorm;

// Float frame for linear/HDR paths where values over 1 must survive to tonemap.
inline constexpr TextureFormat LINEAR_FRAME = TextureFormat::Rgba16Float;

// Native-post intermediate linear-light picture format.
inline constexpr TextureFormat INTERMEDIATE = TextureFormat::Rgba16Float;

[[nodiscard]] constexpr TextureFormat remove_srgb_suffix(TextureFormat format) {
  switch (format) {
    case TextureFormat::Bgra8UnormSrgb:
      return TextureFormat::Bgra8Unorm;
    case TextureFormat::Rgba8UnormSrgb:
      return TextureFormat::Rgba8Unorm;
    default:
      return format;
  }
}

// Frame drawn in LINEAR_FRAME when a linear-capable device draws it and either
// a 0.2 pack picked or the layered HDR frame is active with HDR offered;
// otherwise WIDE_FRAME when wide/smooth HDR output is active and drawable; else
// the swapchain format with its sRGB suffix removed.
[[nodiscard]] constexpr TextureFormat frame_format(
    bool wide_frame, bool hdr_offered, bool device_draws_it,
    TextureFormat swapchain, bool linear_pack, bool layered_hdr_frame,
    bool linear_ok) {
  if (linear_ok && (linear_pack || (layered_hdr_frame && hdr_offered))) {
    return LINEAR_FRAME;
  }
  if (wide_frame && hdr_offered && device_draws_it) {
    return WIDE_FRAME;
  }
  return remove_srgb_suffix(swapchain);
}

// Returns (frame format, layered HDR frame). Layered HDR frame is active for
// HDR float path with HDR offered, linear frame support, and HUD coverage.
[[nodiscard]] constexpr TextureFormat frame_configuration_format(
    bool wide_frame, bool hdr_offered, bool wide_ok, bool linear_ok,
    bool coverage_ok, TextureFormat swapchain, bool linear_pack,
    bool hdr_float) {
  const bool layered = hdr_float && hdr_offered && linear_ok && coverage_ok;
  return frame_format(wide_frame, hdr_offered, wide_ok, swapchain, linear_pack,
                      layered, linear_ok);
}

[[nodiscard]] constexpr bool frame_configuration_layered(
    bool hdr_offered, bool linear_ok, bool coverage_ok, bool hdr_float) {
  return hdr_float && hdr_offered && linear_ok && coverage_ok;
}

struct FrameConfiguration {
  TextureFormat format;
  bool layered;

  friend constexpr bool operator==(const FrameConfiguration&,
                                   const FrameConfiguration&) = default;
};

[[nodiscard]] constexpr FrameConfiguration frame_configuration(
    bool wide_frame, bool hdr_offered, bool wide_ok, bool linear_ok,
    bool coverage_ok, TextureFormat swapchain, bool linear_pack,
    bool hdr_float) {
  const bool layered =
      frame_configuration_layered(hdr_offered, linear_ok, coverage_ok, hdr_float);
  return {
      frame_format(wide_frame, hdr_offered, wide_ok, swapchain, linear_pack,
                   layered, linear_ok),
      layered,
  };
}

// The hand/camera overlays/HUD draw on the frame, except a 0.2 pack's float
// frame without the HUD layer, which finishes on the swapchain's 8-bit format.
[[nodiscard]] constexpr TextureFormat overlay_format(
    TextureFormat frame, bool layered, TextureFormat swapchain) {
  if (frame == LINEAR_FRAME && !layered) {
    return remove_srgb_suffix(swapchain);
  }
  return frame;
}

// Horizon's tone curve runs on the layered frame's world, unless a 0.2 pack's
// [tonemap] already mapped it. One tone mapping, never two.
[[nodiscard]] constexpr bool horizon_tone_curve(bool layered, bool world,
                                                bool pack_tonemap) {
  return layered && world && !pack_tonemap;
}

// HDR gain applies only on a no-pack layered world frame.
[[nodiscard]] constexpr bool no_pack_hdr_gain(bool layered, bool pack,
                                              bool world) {
  return layered && !pack && world;
}

// Light marks are scheduled on HDR non-float frames.
[[nodiscard]] constexpr bool light_marks(TextureFormat format, bool hdr) {
  return hdr && format != LINEAR_FRAME;
}

enum class DownlevelFlags : std::uint32_t {
  Empty = 0,
  IndependentBlend = 1u << 0,
};

[[nodiscard]] constexpr DownlevelFlags operator|(DownlevelFlags a,
                                                 DownlevelFlags b) {
  return static_cast<DownlevelFlags>(static_cast<std::uint32_t>(a) |
                                     static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr bool has_flag(DownlevelFlags value, DownlevelFlags flag) {
  return (static_cast<std::uint32_t>(value) &
          static_cast<std::uint32_t>(flag)) != 0;
}

enum class TextureUsages : std::uint32_t {
  Empty = 0,
  RenderAttachment = 1u << 0,
  TextureBinding = 1u << 1,
};

[[nodiscard]] constexpr TextureUsages operator|(TextureUsages a, TextureUsages b) {
  return static_cast<TextureUsages>(static_cast<std::uint32_t>(a) |
                                    static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr bool has_all(TextureUsages value, TextureUsages flags) {
  return (static_cast<std::uint32_t>(value) & static_cast<std::uint32_t>(flags)) ==
         static_cast<std::uint32_t>(flags);
}

enum class TextureFormatFeatureFlags : std::uint32_t {
  Empty = 0,
  Blendable = 1u << 0,
};

[[nodiscard]] constexpr TextureFormatFeatureFlags operator|(
    TextureFormatFeatureFlags a, TextureFormatFeatureFlags b) {
  return static_cast<TextureFormatFeatureFlags>(
      static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr bool has_flag(TextureFormatFeatureFlags value,
                                      TextureFormatFeatureFlags flag) {
  return (static_cast<std::uint32_t>(value) &
          static_cast<std::uint32_t>(flag)) != 0;
}

struct TextureFormatFeatures {
  TextureUsages allowed_usages = TextureUsages::Empty;
  TextureFormatFeatureFlags flags = TextureFormatFeatureFlags::Empty;
};

namespace hud_coverage {

inline constexpr TextureFormat FORMAT = TextureFormat::R8Unorm;
inline constexpr TextureFormat HUD_FORMAT = TextureFormat::Rgba8Unorm;

[[nodiscard]] constexpr bool supported(std::uint32_t attachments,
                                       DownlevelFlags flags,
                                       TextureFormatFeatures format) {
  return attachments >= 2 &&
         has_flag(flags, DownlevelFlags::IndependentBlend) &&
         has_all(format.allowed_usages,
                 TextureUsages::RenderAttachment | TextureUsages::TextureBinding) &&
         has_flag(format.flags, TextureFormatFeatureFlags::Blendable);
}

}  // namespace hud_coverage

}  // namespace facile::renderer
