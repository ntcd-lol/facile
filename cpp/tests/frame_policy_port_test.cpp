#include "facile/renderer/frame_policy.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <string_view>

namespace fr = facile::renderer;

int main() {
  using F = fr::TextureFormat;

  // float_frames_never_schedule_light_mark_passes
  {
    for (bool hdr : {false, true}) {
      if (fr::light_marks(fr::LINEAR_FRAME, hdr)) {
        std::cerr << "linear frame should not schedule light marks\n";
        return 1;
      }
      for (F format : {fr::WIDE_FRAME, F::Bgra8Unorm, F::Rgba8Unorm, F::Rgb10a2Unorm}) {
        if (fr::light_marks(format, hdr) != hdr) {
          std::cerr << "light_marks mismatch\n";
          return 1;
        }
      }
    }
  }

  // frame_policy_keeps_compatibility_frames_and_requires_layering_for_float_hdr
  {
    for (std::uint32_t bits = 0; bits < 128; ++bits) {
      const bool hdr = (bits & 1u) != 0;
      const bool offered = (bits & 2u) != 0;
      const bool wide_ok = (bits & 4u) != 0;
      const bool float_ok = (bits & 8u) != 0;
      const bool coverage_ok = (bits & 16u) != 0;
      const bool sw = (bits & 32u) != 0;
      const bool smooth = (bits & 64u) != 0;
      for (std::string_view pack : {"none", "0.1", "0.2", "shaders"}) {
        const bool float_hdr = (pack == "none" || pack == "0.2");
        fr::FrameConfiguration expected;
        if (sw && float_ok && float_hdr && hdr && offered && coverage_ok) {
          expected = {fr::LINEAR_FRAME, true};
        } else if (sw && float_ok && pack == "0.2") {
          expected = {fr::LINEAR_FRAME, false};
        } else if (hdr && smooth && offered && wide_ok) {
          expected = {fr::WIDE_FRAME, false};
        } else {
          expected = {F::Bgra8Unorm, false};
        }
        const auto got = fr::frame_configuration(
            hdr && smooth, offered, wide_ok, float_ok, coverage_ok,
            F::Bgra8UnormSrgb, sw && pack == "0.2", sw && hdr && float_hdr);
        if (!(got == expected)) {
          std::cerr << "frame_configuration mismatch bits=" << bits << " pack=" << pack
                    << " got=(" << static_cast<int>(got.format) << "," << got.layered
                    << ") expected=(" << static_cast<int>(expected.format) << ","
                    << expected.layered << ")\n";
          return 2;
        }
      }
    }
  }

  // float_hdr_falls_back_for_each_missing_hud_layer_requirement
  {
    using D = fr::DownlevelFlags;
    using U = fr::TextureUsages;
    using Fl = fr::TextureFormatFeatureFlags;
    const U usages = U::RenderAttachment | U::TextureBinding;
    const std::array<fr::TextureFormatFeatures, 5> cases = {{
        {usages, Fl::Blendable},                                      // attachments=1 case below
        {usages, Fl::Blendable},                                      // flags empty
        {U::TextureBinding, Fl::Blendable},                           // missing render attachment
        {U::RenderAttachment, Fl::Blendable},                         // missing texture binding
        {usages, Fl::Empty},                                          // missing blendable
    }};
    const std::array<std::uint32_t, 5> attachments = {1, 2, 2, 2, 2};
    const std::array<D, 5> flags = {D::IndependentBlend, D::Empty, D::IndependentBlend,
                                    D::IndependentBlend, D::IndependentBlend};
    for (std::size_t i = 0; i < cases.size(); ++i) {
      const bool coverage = fr::hud_coverage::supported(attachments[i], flags[i], cases[i]);
      if (coverage) {
        std::cerr << "hud_coverage should be unsupported case " << i << "\n";
        return 3;
      }
      const auto device = [&](bool wide_frame, bool linear_pack, bool hdr_float) {
        return fr::frame_configuration(wide_frame, true, true, true, coverage, F::Bgra8Unorm,
                                       linear_pack, hdr_float);
      };
      if (!(device(true, false, true) == fr::FrameConfiguration{fr::WIDE_FRAME, false})) return 3;
      if (!(device(false, false, true) == fr::FrameConfiguration{F::Bgra8Unorm, false})) return 3;
      if (!(device(true, true, false) == fr::FrameConfiguration{fr::LINEAR_FRAME, false})) return 3;
      // A 0.2 pack keeps its float frame, without the layer: SDR.
      if (!(device(true, true, true) == fr::FrameConfiguration{fr::LINEAR_FRAME, false})) return 3;
    }
  }

  // a_0_2_pack_without_the_hud_layer_finishes_on_the_swapchains_8_bits
  {
    if (fr::overlay_format(fr::LINEAR_FRAME, false, F::Bgra8UnormSrgb) != F::Bgra8Unorm) {
      std::cerr << "overlay_format bgra srgb\n";
      return 4;
    }
    if (fr::overlay_format(fr::LINEAR_FRAME, false, F::Rgba8Unorm) != F::Rgba8Unorm) {
      std::cerr << "overlay_format rgba\n";
      return 4;
    }
    const std::array<fr::FrameConfiguration, 3> cases = {{
        {fr::LINEAR_FRAME, true},
        {fr::WIDE_FRAME, false},
        {F::Bgra8Unorm, false},
    }};
    for (const auto& c : cases) {
      if (fr::overlay_format(c.format, c.layered, F::Bgra8UnormSrgb) != c.format) {
        std::cerr << "overlay_format passthrough\n";
        return 4;
      }
    }
  }

  // one_tone_curve_runs_on_the_layered_world
  {
    if (!fr::horizon_tone_curve(true, true, false)) return 5;
    if (fr::horizon_tone_curve(true, true, true)) return 5;
    if (fr::horizon_tone_curve(true, false, false)) return 5;
    if (fr::horizon_tone_curve(false, true, false)) return 5;
  }

  // only_a_no_pack_layered_world_applies_hdr_gain
  {
    if (!fr::no_pack_hdr_gain(true, false, true)) return 6;
    if (fr::no_pack_hdr_gain(false, false, true)) return 6;
    if (fr::no_pack_hdr_gain(true, true, true)) return 6;
    if (fr::no_pack_hdr_gain(true, false, false)) return 6;
  }

  std::cout << "frame_policy_port: ok\n";
  return 0;
}
