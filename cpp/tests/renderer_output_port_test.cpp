#include "facile/renderer/output.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace facile::renderer;
using namespace facile::renderer::output;

bool require(bool condition, const char* message) {
  if (!condition) std::cerr << message << '\n';
  return condition;
}

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) < eps; }

// A window whose display offers `hdr` and reports `system` HDR at 400/1000 nits, on a
// device that draws every frame.
std::pair<OutputCapabilities, DisplayReading> window(std::optional<HdrOutput> hdr,
                                                     std::optional<bool> system) {
  return {
      OutputCapabilities{hdr, true, true, true, false},
      DisplayReading{Reported{400u, 1000u, false}, system},
  };
}

// The snapshot a renderer of `caps` and `reading` applies for `settings`, on the frame it
// would be made with.
EffectiveOutput snapshot(const Graphics& settings, const FrameRequest& request,
                         const OutputCapabilities& caps, const DisplayReading& reading) {
  const auto frame = resolve_frame(settings, request, caps, reading, kBgra8UnormSrgb);
  return resolve_output(settings, caps, reading, frame, true);
}

std::string hdr_name(std::optional<HdrOutput> hdr) {
  if (!hdr) return "None";
  return *hdr == HdrOutput::Pq ? "Pq" : "ScRgb";
}
std::string bool_name(std::optional<bool> b) {
  if (!b) return "None";
  return *b ? "true" : "false";
}
std::string mode_name(HdrMode mode) {
  switch (mode) {
    case HdrMode::Off: return "Off";
    case HdrMode::On: return "On";
    case HdrMode::Auto: return "Auto";
  }
  return "?";
}
std::string format_name(VkFormat f) {
  if (f == kLinearFrameFormat) return "LINEAR_FRAME";
  if (f == kWideFrameFormat) return "WIDE_FRAME";
  if (f == kBgra8Unorm) return "Bgra8Unorm";
  if (f == kBgra8UnormSrgb) return "Bgra8UnormSrgb";
  return std::to_string(static_cast<int>(f));
}

} // namespace

int main() {
  // Every mode against every offer, system report, pack and device: HDR output only where
  // the mode asks for it and the destination offers it, and the frame each combination
  // draws in, as `Renderer::new` picked it before the snapshot.
  // Faithful to Rust output.rs: the_resolver_picks_one_output_and_frame_for_each_combination.
  {
    const FrameRequest no_pack{false, false, true};
    const FrameRequest pack_0_2{true, false, true};
    // A 0.1 pack, or none without the float switch; a refused, missing or disabled
    // pick asks as no pack does (`picked_pack_shape`).
    const FrameRequest legacy{false, false, false};
    for (HdrMode mode : kHdrModeAll) {
      for (std::optional<HdrOutput> hdr : {std::optional<HdrOutput>{}, std::optional<HdrOutput>{HdrOutput::Pq},
                                           std::optional<HdrOutput>{HdrOutput::ScRgb}}) {
        for (std::optional<bool> system : {std::optional<bool>{}, std::optional<bool>{false},
                                           std::optional<bool>{true}}) {
          for (const auto& [request, name] : std::vector<std::pair<FrameRequest, const char*>>{
                   {no_pack, "no pack"}, {pack_0_2, "0.2"}, {legacy, "0.1"}}) {
            for (const auto& [float_frame, hud_layer_cap] :
                 std::vector<std::pair<bool, bool>>{{true, true}, {true, false}, {false, true}, {false, false}}) {
              for (bool smooth : {false, true}) {
                Graphics settings;
                settings.hdr = mode;
                settings.hdr_smooth_gradients = smooth;
                auto [caps, reading] = window(hdr, system);
                caps.float_frame = float_frame;
                caps.hud_layer = hud_layer_cap;
                const auto out = snapshot(settings, request, caps, reading);
                bool wanted_hdr = false;
                switch (mode) {
                  case HdrMode::Off: wanted_hdr = false; break;
                  case HdrMode::On: wanted_hdr = true; break;
                  case HdrMode::Auto: wanted_hdr = hdr.has_value() && system.has_value() && *system; break;
                }
                const bool layered = request.hdr_float && wanted_hdr && hdr.has_value() &&
                                     float_frame && hud_layer_cap;
                VkFormat format = kBgra8Unorm;
                if (float_frame && (request.linear_pack || layered)) {
                  format = kLinearFrameFormat;
                } else if (wanted_hdr && smooth && hdr.has_value()) {
                  format = kWideFrameFormat;
                } else {
                  format = kBgra8Unorm;
                }
                const std::string case_name = mode_name(mode) + " " + hdr_name(hdr) + " " +
                                              bool_name(system) + " " + name + " float " +
                                              (float_frame ? "1" : "0") + " layer " +
                                              (hud_layer_cap ? "1" : "0") + " smooth " +
                                              (smooth ? "1" : "0");
                if (out.frame.format != format) {
                  std::cerr << case_name << " format got " << format_name(out.frame.format)
                            << " expected " << format_name(format) << '\n';
                  return 1;
                }
                if (out.frame.hud_layer != layered) {
                  std::cerr << case_name << " hud_layer\n";
                  return 1;
                }
                // A 0.2 pack's float frame without the layer finishes on 8 bits.
                const VkFormat overlays = (format == kLinearFrameFormat && !layered) ? kBgra8Unorm : format;
                if (out.frame.overlay_format != overlays) {
                  std::cerr << case_name << " overlay_format got " << format_name(out.frame.overlay_format)
                            << " expected " << format_name(overlays) << '\n';
                  return 1;
                }
                const std::optional<HdrOutput> encoding =
                    (wanted_hdr && overlays == format) ? hdr : std::nullopt;
                if (out.encoding != encoding) {
                  std::cerr << case_name << " encoding\n";
                  return 1;
                }
                if (out.requests_hdr_mode(mode) != wanted_hdr) {
                  std::cerr << case_name << " requests_hdr\n";
                  return 1;
                }
                if (out.offered != hdr || out.system_hdr != system) {
                  std::cerr << case_name << " offered/system\n";
                  return 1;
                }
                // A 0.2 pack sees the HDR display only on the layered frame.
                const bool display_hdr = encoding.has_value() && layered;
                if (out.display().hdr != display_hdr) {
                  std::cerr << case_name << " display.hdr\n";
                  return 1;
                }
              }
            }
          }
        }
      }
    }
  }

  // Nothing is presented without a surface or an offscreen target, and the requested mode
  // stays as it was: only the output follows.
  // Faithful to Rust: a_destination_that_presents_nothing_is_sdr.
  {
    Graphics settings;
    settings.hdr = HdrMode::On;
    auto [caps, reading] = window(HdrOutput::Pq, true);
    const FrameRequest request{};
    const auto frame = resolve_frame(settings, request, caps, reading, kBgra8Unorm);
    const auto off = resolve_output(settings, caps, reading, frame, false);
    const auto on = resolve_output(settings, caps, reading, frame, true);
    if (off.encoding.has_value()) {
      std::cerr << "presents nothing should be SDR\n";
      return 1;
    }
    if (!on.encoding.has_value() || *on.encoding != HdrOutput::Pq) {
      std::cerr << "presents should be HDR\n";
      return 1;
    }
    if (settings.hdr != HdrMode::On) {
      std::cerr << "mode must stay\n";
      return 1;
    }
  }

  // A window on the driver a start failed on stays SDR, on an SDR frame, whatever the
  // mode, and the mode stays as chosen; another driver tries HDR again, and an offscreen
  // renderer (no driver) never holds HDR back.
  // Faithful to Rust: a_failed_start_holds_hdr_back_on_its_driver_only.
  {
    const std::string failed = "Vulkan 10de:2684 GPU; driver; 1.0";
    for (HdrMode mode : {HdrMode::On, HdrMode::Auto}) {
      Graphics settings;
      settings.hdr = mode;
      settings.hdr_failed_start = failed;
      const FrameRequest request{false, false, true};
      auto eval = [&](std::optional<std::string_view> driver) -> EffectiveOutput {
        auto [caps, reading] = window(HdrOutput::Pq, true);
        caps.held = held(settings, driver);
        return snapshot(settings, request, caps, reading);
      };
      const auto out = eval(std::string_view(failed));
      if (out.encoding.has_value()) { std::cerr << "held should be SDR\n"; return 1; }
      if (out.frame.format != kBgra8Unorm) { std::cerr << "held should be 8-bit frame\n"; return 1; }
      if (out.frame.hud_layer || !out.held || out.requests_hdr_mode(mode)) {
        std::cerr << "held flags\n"; return 1;
      }
      // Still offered: the page lets the player pick a mode to try again.
      if (!out.hdr_offered()) { std::cerr << "held should still be offered\n"; return 1; }
      if (settings.hdr != mode) { std::cerr << "mode must stay\n"; return 1; }
      for (std::optional<std::string_view> driver :
           {std::optional<std::string_view>{std::string_view("Vulkan 10de:2684 GPU; driver; 1.1")},
            std::optional<std::string_view>{}}) {
        const auto out2 = eval(driver);
        if (!out2.encoding.has_value() || *out2.encoding != HdrOutput::Pq) {
          std::cerr << "other driver should get HDR\n"; return 1;
        }
        if (out2.frame.format != kLinearFrameFormat) {
          std::cerr << "other driver should get LINEAR_FRAME\n"; return 1;
        }
        if (out2.held || !out2.requests_hdr_mode(mode)) {
          std::cerr << "other driver flags\n"; return 1;
        }
      }
    }
    // A marker that named no driver holds on whichever window comes first.
    Graphics legacy;
    legacy.hdr = HdrMode::On;
    legacy.hdr_failed_start = std::string("");
    if (!held(legacy, std::optional<std::string_view>{std::string_view(failed)})) {
      std::cerr << "empty marker should hold\n"; return 1;
    }
    if (held(legacy, std::optional<std::string_view>{})) {
      std::cerr << "offscreen never held\n"; return 1;
    }
  }

  // Linear light / float frame cases from Rust tests.
  // Faithful to resolve_frame + linear_blend semantics: linear light is stored only on LINEAR_FRAME
  // when linear_blend is requested; 0.2 pack linear_pack selects LINEAR_FRAME when float frame is available.
  {
    auto [caps, reading] = window(HdrOutput::Pq, true);
    Graphics settings;
    settings.hdr = HdrMode::On;
    // 0.2 pack with linear blend on float-capable device: LINEAR_FRAME and linear_light true.
    FrameRequest req{true, true, true};
    auto frame = resolve_frame(settings, req, caps, reading, kBgra8UnormSrgb);
    if (frame.format != kLinearFrameFormat || !frame.linear_light || !frame.hud_layer) {
      std::cerr << "linear blend float frame case failed\n"; return 1;
    }
    // Same request but device cannot draw float frame: falls back, no linear light stored.
    caps.float_frame = false;
    caps.hud_layer = false;
    frame = resolve_frame(settings, req, caps, reading, kBgra8UnormSrgb);
    if (frame.format == kLinearFrameFormat) {
      std::cerr << "no-float should not be LINEAR_FRAME\n"; return 1;
    }
    if (frame.linear_light) {
      std::cerr << "no-float should not store linear light\n"; return 1;
    }
    // 0.2 pack linear_pack without linear_blend: LINEAR_FRAME but linear_light false.
    auto [caps2, reading2] = window(HdrOutput::Pq, true);
    FrameRequest req2{true, false, true};
    frame = resolve_frame(settings, req2, caps2, reading2, kBgra8UnormSrgb);
    if (frame.format != kLinearFrameFormat || frame.linear_light) {
      std::cerr << "linear_pack without linear_blend should be LINEAR_FRAME without linear_light\n"; return 1;
    }
  }

  // A scaled screenshot of the layered frame keeps HDR, and a 0.2 pack reads the window's
  // display in it, not SDR's; the 16-bit and the 8-bit frames shoot SDR, as do SDR windows.
  // Faithful to Rust: a_scaled_screenshot_keeps_the_display_only_on_the_layered_frame.
  {
    Graphics on;
    on.hdr = HdrMode::On;
    const FrameRequest no_pack{false, false, true};
    auto [caps, reading] = window(HdrOutput::Pq, true);
    const auto layered = snapshot(on, no_pack, caps, reading);
    if (!layered.frame.hud_layer || !layered.display().hdr) {
      std::cerr << "layered should be hdr display\n"; return 1;
    }
    const auto shot = layered.scaled_screenshot();
    if (!shot.encoding.has_value() || *shot.encoding != HdrOutput::Pq) {
      std::cerr << "scaled screenshot keeps encoding\n"; return 1;
    }
    if (!(shot.display() == layered.display())) {
      std::cerr << "scaled screenshot keeps display\n"; return 1;
    }
    Graphics off;
    const auto out_16 = snapshot(on, FrameRequest{}, caps, reading);
    const auto out_sdr = snapshot(off, no_pack, caps, reading);
    for (const auto* out_ptr : {&out_16, &out_sdr}) {
      const auto& out = *out_ptr;
      const auto s = out.scaled_screenshot();
      if (s.encoding.has_value()) { std::cerr << "non-layered screenshot should be SDR\n"; return 1; }
      if (!(s.display() == DisplayValues::sdr())) { std::cerr << "non-layered display should be SDR\n"; return 1; }
      if (!(s.frame == out.frame)) { std::cerr << "screenshot frame should be unchanged\n"; return 1; }
    }
  }

  // What a 0.2 pack reads of the display: the headroom the tone curve eases into, never
  // below 1, and the black Horizon lifts after it, never above paper white.
  // Faithful to Rust: the_display_a_pack_reads_is_the_one_the_curve_maps_to.
  {
    const auto d = DisplayValues::hdr_values({203.0f, 1000.0f, 0.05f});
    if (!near(d.headroom, 1000.0f / 203.0f) || !near(d.paper_white, 203.0f) || !near(d.black_level, 0.05f)) {
      std::cerr << "display values\n"; return 1;
    }
    if (std::fabs(d.peak - 1000.0f) > 1e-3f) { std::cerr << "display peak\n"; return 1; }
    // A peak under paper white has no headroom: the display tops out at white.
    const auto d2 = DisplayValues::hdr_values({203.0f, 150.0f, 400.0f});
    if (!near(d2.headroom, 1.0f) || !near(d2.paper_white, 203.0f) || !near(d2.peak, 203.0f) || !near(d2.black_level, 203.0f)) {
      std::cerr << "clamped display values\n"; return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
