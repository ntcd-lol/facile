#pragma once

#include "facile/renderer/linear_blend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <vulkan/vulkan.h>

namespace facile::renderer::output {

// The output each renderer owns (docs/design/hdr-linear-light.md): what its destination
// offers and its display reports, resolved with the settings and the pack into one snapshot
// that the settings screens, calibration, F3 and the frame read. Nothing here is shared
// between renderers. A split view or an offscreen renderer never changes what a window
// offers or reports.

// Vulkan format constants matching Rust wgpu::TextureFormat constants in gfx.rs/frame policy.
inline constexpr VkFormat kWideFrameFormat = VK_FORMAT_R16G16B16A16_UNORM;    // Rgba16Unorm
inline constexpr VkFormat kLinearFrameFormatAlias = kLinearFrameFormat;       // Rgba16Float, from linear_blend.hpp
inline constexpr VkFormat kBgra8Unorm = VK_FORMAT_B8G8R8A8_UNORM;
inline constexpr VkFormat kBgra8UnormSrgb = VK_FORMAT_B8G8R8A8_SRGB;

// The swapchain's 8-bit format, as without HDR: wgpu's remove_srgb_suffix() equivalent.
[[nodiscard]] inline VkFormat remove_srgb_suffix(VkFormat format) {
  switch (format) {
    case VK_FORMAT_B8G8R8A8_SRGB:
      return VK_FORMAT_B8G8R8A8_UNORM;
    case VK_FORMAT_R8G8B8A8_SRGB:
      return VK_FORMAT_R8G8B8A8_UNORM;
    default:
      return format;
  }
}

// The HDR swapchain output a surface presents to (hdr.rs Output).
enum class HdrOutput : std::uint8_t {
  Pq,
  ScRgb,
};

[[nodiscard]] inline std::string_view hdr_output_name(HdrOutput output) {
  switch (output) {
    case HdrOutput::Pq:
      return "HDR10 (PQ)";
    case HdrOutput::ScRgb:
      return "scRGB";
  }
  return "HDR10 (PQ)";
}

// HDR output mode (graphics.rs HdrMode).
enum class HdrMode : std::uint8_t {
  Off,
  On,
  Auto,
};

inline constexpr std::array<HdrMode, 3> kHdrModeAll = {HdrMode::Off, HdrMode::On, HdrMode::Auto};

[[nodiscard]] inline std::string_view hdr_mode_key(HdrMode mode) {
  switch (mode) {
    case HdrMode::Off:
      return "false";
    case HdrMode::On:
      return "true";
    case HdrMode::Auto:
      return "auto";
  }
  return "false";
}

[[nodiscard]] inline std::string_view hdr_mode_label(HdrMode mode) {
  switch (mode) {
    case HdrMode::Off:
      return "Off";
    case HdrMode::On:
      return "On";
    case HdrMode::Auto:
      return "Auto";
  }
  return "Off";
}

// What the system reports for the display HDR output goes to, in nits in HDR output's
// scale (graphics.rs Reported).
struct Reported {
  std::uint32_t paper_white = 0;
  std::uint32_t peak = 0;
  bool peak_guessed = false;

  [[nodiscard]] friend bool operator==(const Reported&, const Reported&) = default;
};

// The minimal graphics settings resolve_frame/resolve_output read (graphics.rs Graphics).
struct Graphics {
  HdrMode hdr = HdrMode::Off;
  std::uint32_t hdr_paper_white = 0;
  std::uint32_t hdr_peak = 0;
  std::uint32_t hdr_black_level = 0;
  std::uint32_t hdr_ui_nits = 0;
  bool hdr_smooth_gradients = true;
  std::optional<std::string> hdr_failed_start;

  // Whether HDR output is held back on a window whose graphics driver is `driver`
  // (Graphics::hdr_held). Empty marker holds on whichever window comes first.
  [[nodiscard]] bool hdr_held(std::string_view driver) const {
    if (!hdr_failed_start.has_value()) return false;
    const std::string_view failed = *hdr_failed_start;
    if (failed.empty()) return true;
    return failed == driver;
  }

  [[nodiscard]] std::uint32_t paper_white_nits(const std::optional<Reported>& reported) const {
    if (hdr_paper_white == 0) return reported.has_value() ? reported->paper_white : 203u;
    return hdr_paper_white;
  }
  [[nodiscard]] std::uint32_t ui_nits(const std::optional<Reported>& reported) const {
    if (hdr_ui_nits == 0) return paper_white_nits(reported);
    return hdr_ui_nits;
  }
  [[nodiscard]] std::uint32_t peak_nits(const std::optional<Reported>& reported) const {
    if (hdr_peak == 0) return reported.has_value() ? reported->peak : 1000u;
    return hdr_peak;
  }
  [[nodiscard]] float black_level_nits() const {
    return static_cast<float>(hdr_black_level) / 100.0f;
  }
};

// What a renderer's destination and device can draw and present.
struct OutputCapabilities {
  std::optional<HdrOutput> hdr;
  bool wide_frame = false;
  bool float_frame = false;
  bool hud_layer = false;
  bool held = false;

  [[nodiscard]] friend bool operator==(const OutputCapabilities&, const OutputCapabilities&) = default;
};

// Whether HDR output is held back on a renderer whose window's graphics driver is `driver`
// (`None` offscreen, which never holds it back: only a window writes the marker).
[[nodiscard]] inline bool held(const Graphics& settings, const std::optional<std::string_view>& driver) {
  return driver.has_value() && settings.hdr_held(*driver);
}

// What the system last reported for a renderer's display: its luminance, and whether it
// shows HDR (`None`: it doesn't say, or nobody asked, as with HDR Off and offscreen).
struct DisplayReading {
  std::optional<Reported> luminance;
  std::optional<bool> hdr;

  [[nodiscard]] friend bool operator==(const DisplayReading&, const DisplayReading&) = default;

  // The watch stopped (HDR Off asks the system nothing): no system report. The luminance
  // it last reported stays, which the settings' Auto values show.
  void stop_watching() { hdr.reset(); }
};

// What the picked pack asks of the frame (`picked_pack_shape`).
struct FrameRequest {
  bool linear_pack = false;
  bool linear_blend = false;
  bool hdr_float = false;

  [[nodiscard]] friend bool operator==(const FrameRequest&, const FrameRequest&) = default;
};

// What a renderer's frame is drawn in, and what the hand, overlays and HUD draw on.
struct FrameConfiguration {
  VkFormat format = kBgra8Unorm;
  VkFormat overlay_format = kBgra8Unorm;
  bool hud_layer = false;
  bool linear_light = false;

  [[nodiscard]] friend bool operator==(const FrameConfiguration&, const FrameConfiguration&) = default;
};

// The display a 0.2 pack's `Frame` describes (docs/api/shaders-reference-0.2.md).
struct DisplayValues {
  bool hdr = false;
  float headroom = 1.0f;
  float paper_white = 80.0f;
  float peak = 80.0f;
  float black_level = 0.0f;

  [[nodiscard]] friend bool operator==(const DisplayValues&, const DisplayValues&) = default;

  static constexpr DisplayValues sdr() {
    return DisplayValues{false, 1.0f, 80.0f, 80.0f, 0.0f};
  }

  // The values HDR output's last pass maps to: the headroom never below 1, and the black
  // level never above paper white.
  [[nodiscard]] static DisplayValues hdr_values(std::array<float, 3> nits) {
    const float paper_white = std::max(1.0f, nits[0]);
    const float headroom = std::max(1.0f, nits[1] / paper_white);
    return DisplayValues{
        true,
        headroom,
        paper_white,
        paper_white * headroom,
        std::clamp(nits[2], 0.0f, paper_white),
    };
  }
};

// Frame format decisions (frame_policy.rs).

// What a renderer's frame is drawn in: `LINEAR_FRAME` under the switch where the device draws
// it, for a 0.2 pack, or for the layered HDR frame where the surface offers HDR output
// (`linear`: `(a 0.2 pack picked, the layered HDR frame, the device draws it)`); else
// `WIDE_FRAME` when it is made with HDR on and Smooth Gradients (`wide_frame`,
// `resolve_frame`), the surface offering HDR output (`hdr_offered`) and the device
// drawing it (`draws_wide_frame`). Else the swapchain's 8-bit format, as without HDR.
[[nodiscard]] inline VkFormat frame_format(bool wide_frame, bool hdr_offered, bool device_draws_it,
                                           VkFormat swapchain,
                                           std::array<bool, 3> linear) {
  if (linear[2] && (linear[0] || (linear[1] && hdr_offered))) {
    return kLinearFrameFormat;
  }
  if (wide_frame && hdr_offered && device_draws_it) {
    return kWideFrameFormat;
  }
  return remove_srgb_suffix(swapchain);
}

// The frame's format, and whether it is the layered HDR frame (HUD coverage): for HDR on
// under the switch (`hdr_float`), with no pack or a 0.2 one, where the device keeps the HUD
// on a layer of its own.
[[nodiscard]] inline std::pair<VkFormat, bool> frame_configuration(bool wide_frame,
                                                                   std::array<bool, 4> device,
                                                                   VkFormat swapchain,
                                                                   bool linear_pack,
                                                                   bool hdr_float) {
  const auto [hdr_offered, wide_ok, linear_ok, coverage_ok] = device;
  const bool layered = hdr_float && hdr_offered && linear_ok && coverage_ok;
  return {
      frame_format(wide_frame, hdr_offered, wide_ok, swapchain,
                   {linear_pack, layered, linear_ok}),
      layered,
  };
}

// What the hand, the camera overlays and the HUD draw on: the frame, except for a 0.2 pack's
// float frame without the HUD's layer, which is SDR: the pack's picture finishes on the
// swapchain's 8-bit format first, so they clip and blend per draw as on vanilla's frame.
[[nodiscard]] inline VkFormat overlay_format(VkFormat frame, bool layered, VkFormat swapchain) {
  if (frame == kLinearFrameFormat && !layered) {
    return remove_srgb_suffix(swapchain);
  }
  return frame;
}

[[nodiscard]] inline bool requests_hdr(HdrMode mode, bool offered, std::optional<bool> system) {
  switch (mode) {
    case HdrMode::Off:
      return false;
    case HdrMode::On:
      return true;
    case HdrMode::Auto:
      return offered && system.has_value() && *system;
  }
  return false;
}

// Whether `settings` ask for HDR on a destination of `caps` whose display reports `reading`.
[[nodiscard]] inline bool wanted(const Graphics& settings, const OutputCapabilities& caps,
                                 const DisplayReading& reading) {
  return !caps.held && requests_hdr(settings.hdr, caps.hdr.has_value(), reading.hdr);
}

// The frame a renderer made now draws in, for `settings`, the pack's `request`, what the
// destination and device can do (`caps`) and what the display reports.
[[nodiscard]] inline FrameConfiguration resolve_frame(const Graphics& settings,
                                                     const FrameRequest& request,
                                                     const OutputCapabilities& caps,
                                                     const DisplayReading& reading,
                                                     VkFormat swapchain) {
  const bool wants_hdr = wanted(settings, caps, reading);
  const auto [format, hud_layer] = frame_configuration(
      wants_hdr && settings.hdr_smooth_gradients,
      {caps.hdr.has_value(), caps.wide_frame, caps.float_frame, caps.hud_layer},
      swapchain, request.linear_pack, request.hdr_float && wants_hdr);
  return FrameConfiguration{
      format,
      overlay_format(format, hud_layer, swapchain),
      hud_layer,
      stores_linear(request.linear_blend, format),
  };
}

// One renderer's output as applied, with what its destination offers and reports.
struct EffectiveOutput {
  std::optional<HdrOutput> offered;
  std::optional<bool> system_hdr;
  std::optional<Reported> reported;
  bool wide_frame_supported = false;
  bool held = false;
  std::optional<HdrOutput> encoding;
  FrameConfiguration frame;
  std::array<float, 3> nits = {203.0f, 1000.0f, 0.0f};
  float ui_brightness = 1.0f;
  bool pack_lights = false;

  [[nodiscard]] friend bool operator==(const EffectiveOutput&, const EffectiveOutput&) = default;

  // No destination yet: nothing offered or reported, SDR on an 8-bit frame.
  static EffectiveOutput none() {
    return EffectiveOutput{
        std::nullopt,
        std::nullopt,
        std::nullopt,
        false,
        false,
        std::nullopt,
        FrameConfiguration{kBgra8Unorm, kBgra8Unorm, false, false},
        {203.0f, 1000.0f, 0.0f},
        1.0f,
        false,
    };
  }

  [[nodiscard]] bool hdr_offered() const { return offered.has_value(); }
  [[nodiscard]] bool hdr_on() const { return encoding.has_value(); }

  // Whether `mode` asks for HDR here: On always, Auto where the destination offers it and
  // the display reports HDR, neither while HDR output is held back.
  [[nodiscard]] bool requests_hdr_mode(HdrMode mode) const {
    return !held && requests_hdr(mode, offered.has_value(), system_hdr);
  }

  // What a 0.2 pack's `Frame` describes: the HDR display on the layered frame, whose
  // picture is light; SDR otherwise.
  [[nodiscard]] DisplayValues display() const {
    if (encoding.has_value() && frame.hud_layer) return DisplayValues::hdr_values(nits);
    return DisplayValues::sdr();
  }

  // What a scaled screenshot's frame is drawn for: the layered frame keeps HDR, whose world
  // light and HUD layer make the screenshot; any other frame is drawn without HDR, SDR.
  [[nodiscard]] EffectiveOutput scaled_screenshot() const {
    EffectiveOutput out = *this;
    if (!frame.hud_layer) out.encoding.reset();
    return out;
  }
};

// The output `settings` ask for on `frame`, the frame the renderer has: HDR output where the
// mode asks for it, the destination offers it, presents, and the overlays draw on the frame.
[[nodiscard]] inline EffectiveOutput resolve_output(const Graphics& settings,
                                                    const OutputCapabilities& caps,
                                                    const DisplayReading& reading,
                                                    const FrameConfiguration& frame,
                                                    bool presents) {
  const bool wants_hdr = wanted(settings, caps, reading);
  EffectiveOutput out;
  out.offered = caps.hdr;
  out.system_hdr = reading.hdr;
  out.reported = reading.luminance;
  out.wide_frame_supported = caps.wide_frame;
  out.held = caps.held;
  out.encoding = (caps.hdr.has_value() && wants_hdr && presents && frame.overlay_format == frame.format)
                     ? caps.hdr
                     : std::nullopt;
  out.frame = frame;
  out.nits = {
      static_cast<float>(settings.paper_white_nits(reading.luminance)),
      static_cast<float>(settings.peak_nits(reading.luminance)),
      settings.black_level_nits(),
  };
  out.ui_brightness = static_cast<float>(settings.ui_nits(reading.luminance)) /
                      static_cast<float>(settings.paper_white_nits(reading.luminance));
  out.pack_lights = false;
  return out;
}

} // namespace facile::renderer::output
