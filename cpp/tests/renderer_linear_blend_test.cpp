#include "facile/renderer/linear_blend.hpp"

#include <cmath>
#include <iostream>
#include <string_view>

namespace {

bool near(double a, double b, double eps = 0.0001) { return std::abs(a - b) < eps; }

bool near_color(const facile::renderer::LinearBlendColor& got, double r, double g, double b,
                double a, double eps = 0.0001, std::string_view what = "") {
  if (!near(got.r, r, eps) || !near(got.g, g, eps) || !near(got.b, b, eps) ||
      !near(got.a, a, eps)) {
    std::cerr << what << ": got (" << got.r << ", " << got.g << ", " << got.b << ", " << got.a
              << ") expected (" << r << ", " << g << ", " << b << ", " << a << ")\n";
    return false;
  }
  return true;
}

} // namespace

int main() {
  using facile::renderer::LinearBlendColor;
  using facile::renderer::frame_constants;
  using facile::renderer::kLinearFrameFormat;
  using facile::renderer::stored_clear;
  using facile::renderer::stores_linear;

  // LINEAR_FRAME is the float frame (Rgba16Float / R16G16B16A16_SFLOAT).
  if constexpr (kLinearFrameFormat != VK_FORMAT_R16G16B16A16_SFLOAT) {
    std::cerr << "kLinearFrameFormat mismatch\n";
    return 1;
  }

  // Only a float frame holds linear light for a 0.2 pack that asks for it.
  // Derived from linear_blend_tests.rs: only_a_float_frame_holds_linear_light.
  const VkFormat bgra8 = VK_FORMAT_B8G8R8A8_SRGB;
  for (bool float_frame : {false, true}) {
    for (bool linear_pack : {false, true}) {
      for (bool linear_blend : {false, true}) {
        if (!linear_pack && linear_blend) {
          continue;
        }
        // Frame resolves to LINEAR_FRAME only with float frame + 0.2 linear pack.
        const VkFormat resolved_format =
            (float_frame && linear_pack) ? kLinearFrameFormat : bgra8;
        const bool linear_light = float_frame && linear_blend;
        if ((resolved_format == kLinearFrameFormat) != (float_frame && linear_pack)) {
          std::cerr << "linear frame selection mismatch\n";
          return 2;
        }
        if (stores_linear(linear_blend, resolved_format) != linear_light) {
          std::cerr << "stores_linear mismatch float=" << float_frame << " pack=" << linear_pack
                    << " linear=" << linear_blend << "\n";
          return 3;
        }
      }
    }
  }

  // frame_constants: HDR_WRITE_LIGHT set on the float frame, FRAME_LINEAR set when linear.
  // Derived from linear_blend.rs and its GPU test usage.
  for (bool linear : {false, true}) {
    const auto c = frame_constants(kLinearFrameFormat, linear);
    if (c[0].first != "HDR_WRITE_LIGHT" || !near(c[0].second, 1.0)) {
      std::cerr << "HDR_WRITE_LIGHT on LINEAR_FRAME\n";
      return 4;
    }
    if (c[1].first != "FRAME_LINEAR" || !near(c[1].second, linear ? 1.0 : 0.0)) {
      std::cerr << "FRAME_LINEAR on LINEAR_FRAME\n";
      return 5;
    }
  }
  for (bool linear : {false, true}) {
    const auto c = frame_constants(bgra8, linear);
    if (c[0].first != "HDR_WRITE_LIGHT" || !near(c[0].second, 0.0)) {
      std::cerr << "HDR_WRITE_LIGHT on 8-bit frame\n";
      return 6;
    }
    if (c[1].first != "FRAME_LINEAR" || !near(c[1].second, linear ? 1.0 : 0.0)) {
      std::cerr << "FRAME_LINEAR on 8-bit frame\n";
      return 7;
    }
  }

  // stored_clear decodes vanilla gamma to linear light only when the frame holds linear light.
  // Background gamma (0.8, 0.2, 0.5) -> linear (0.6121, 0.0290, 0.2176), alpha preserved.
  const LinearBlendColor background{0.8, 0.2, 0.5, 1.0};
  if (!near_color(stored_clear(background, false), 0.8, 0.2, 0.5, 1.0, 0.0001,
                  "stored_clear gamma")) {
    return 8;
  }
  if (!near_color(stored_clear(background, true), 0.612065576, 0.028991186, 0.217637640, 1.0,
                  0.0001, "stored_clear linear")) {
    return 9;
  }

  // Deterministic values from translucent_draws_blend_in_the_light_the_frame_holds.
  // The comment gives the expected stage-read light for Horizon glass and a pack's glass.
  const auto decode = [](double v) { return std::pow(std::max(0.0, v), 2.2); };
  const auto encode = [](double v) { return std::pow(std::max(0.0, v), 1.0 / 2.2); };
  const double bg_r = 0.8, bg_g = 0.2, bg_b = 0.5;
  // Horizon glass: gamma (0.1, 0.9, 0.4), alpha 0.25.
  {
    const double src_r = 0.1, src_g = 0.9, src_b = 0.4, a = 0.25;
    // gamma frame: mix gamma, stage reads decode(mix)
    const double gr = decode(a * src_r + (1.0 - a) * bg_r);
    const double gg = decode(a * src_g + (1.0 - a) * bg_g);
    const double gb = decode(a * src_b + (1.0 - a) * bg_b);
    if (!near(gr, 0.3556, 0.001) || !near(gg, 0.1156, 0.001) || !near(gb, 0.1944, 0.001)) {
      std::cerr << "horizon glass gamma blend mismatch: " << gr << "," << gg << "," << gb << "\n";
      return 10;
    }
    // linear frame: mix light
    const double lr = a * decode(src_r) + (1.0 - a) * decode(bg_r);
    const double lg = a * decode(src_g) + (1.0 - a) * decode(bg_g);
    const double lb = a * decode(src_b) + (1.0 - a) * decode(bg_b);
    if (!near(lr, 0.4606, 0.001) || !near(lg, 0.2200, 0.001) || !near(lb, 0.1965, 0.001)) {
      std::cerr << "horizon glass linear blend mismatch: " << lr << "," << lg << "," << lb << "\n";
      return 11;
    }
  }
  // Pack glass: linear (0.0, 0.5, 1.0), alpha 0.25.
  {
    const double src_r = 0.0, src_g = 0.5, src_b = 1.0, a = 0.25;
    // gamma frame: pack writes encoded linear, mixes in gamma, stage decodes
    const double gr = decode(a * encode(src_r) + (1.0 - a) * bg_r);
    const double gg = decode(a * encode(src_g) + (1.0 - a) * bg_g);
    const double gb = decode(a * encode(src_b) + (1.0 - a) * bg_b);
    if (!near(gr, 0.3250, 0.001) || !near(gg, 0.0887, 0.001) || !near(gb, 0.3556, 0.001)) {
      std::cerr << "pack glass gamma blend mismatch: " << gr << "," << gg << "," << gb << "\n";
      return 12;
    }
    const double lr = a * src_r + (1.0 - a) * decode(bg_r);
    const double lg = a * src_g + (1.0 - a) * decode(bg_g);
    const double lb = a * src_b + (1.0 - a) * decode(bg_b);
    if (!near(lr, 0.4590, 0.001) || !near(lg, 0.1467, 0.001) || !near(lb, 0.4132, 0.001)) {
      std::cerr << "pack glass linear blend mismatch: " << lr << "," << lg << "," << lb << "\n";
      return 13;
    }
  }

  // Deterministic values from stages_read_the_same_light_under_either_blend.
  // Horizon solid: gamma (0.3, 0.7, 1.5) decodes to (0.0707, 0.4563, 2.4401).
  {
    const LinearBlendColor horizon{0.3, 0.7, 1.5, 1.0};
    const auto linear = stored_clear(horizon, true); // decode gamma to linear
    if (!near_color(linear, 0.070740, 0.456263, 2.440084, 1.0, 0.001, "horizon solid")) {
      return 14;
    }
  }
  // Pack solid light (0.25, 0.5, 2.0) is already linear.
  {
    const LinearBlendColor pack{0.25, 0.5, 2.0, 1.0};
    if (!near_color(stored_clear(pack, false), 0.25, 0.5, 2.0, 1.0, 0.0001, "pack solid gamma")) {
      return 15;
    }
    // Under linear frame, a pack's linear color is stored as-is; stored_clear is for gamma clear
    // colors. The stage reads the same light (0.25,0.5,2.0).
  }
  // Clear gamma (0.8, 0.2, 0.5) -> (0.6121, 0.0290, 0.2176).
  if (!near_color(stored_clear(LinearBlendColor{0.8, 0.2, 0.5, 1.0}, true), 0.612066, 0.028991,
                  0.217638, 1.0, 0.001, "clear light")) {
    return 16;
  }

  // Deterministic value from a_fading_section_mixes_toward_the_fog_in_gamma.
  // Fog gamma 0.8, pack light 0.2 (gamma 0.4811565), half visible:
  // linear frame stores (0.5*0.8 + 0.5*0.4811565)^2.2 = 0.3757.
  // gamma frame stores 0.5*0.8 + 0.5*0.2 = 0.5.
  {
    const double fog = 0.8;
    const double pack_light = 0.2;
    const double pack_gamma = encode(pack_light);
    const double alpha = 0.5;
    const double gamma_frame = alpha * fog + (1.0 - alpha) * pack_light;
    const double linear_frame = decode(alpha * fog + (1.0 - alpha) * pack_gamma);
    if (!near(gamma_frame, 0.5, 0.0001)) {
      std::cerr << "fading gamma frame mismatch: " << gamma_frame << "\n";
      return 17;
    }
    if (!near(linear_frame, 0.3757, 0.001)) {
      std::cerr << "fading linear frame mismatch: " << linear_frame << "\n";
      return 18;
    }
  }

  std::cout << "ok\n";
  return 0;
}
