#include "facile/renderer/hdr_light.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

bool nearly_equal(float a, float b, float eps = 1e-5F) {
  return std::fabs(a - b) <= eps;
}

bool nearly_equal(double a, double b, double eps = 1e-9) {
  return std::fabs(a - b) <= eps;
}

bool vec3_near(facile::renderer::hdr_light::Vec3 a, facile::renderer::hdr_light::Vec3 b,
               float eps = 1e-5F) {
  return nearly_equal(a.r, b.r, eps) && nearly_equal(a.g, b.g, eps) && nearly_equal(a.b, b.b, eps);
}

bool vec4_near(facile::renderer::hdr_light::Vec4 a, facile::renderer::hdr_light::Vec4 b,
               float eps = 1e-5F) {
  return nearly_equal(a.r, b.r, eps) && nearly_equal(a.g, b.g, eps) &&
         nearly_equal(a.b, b.b, eps) && nearly_equal(a.a, b.a, eps);
}

std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::string normalize_newlines(std::string s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\r') {
      if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
      out.push_back('\n');
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

} // namespace

int main() {
  using namespace facile::renderer::hdr_light;
  int failures = 0;
  const auto expect = [&](bool ok, const char* name) {
    if (!ok) {
      std::cerr << "FAIL: " << name << "\n";
      ++failures;
    }
  };

  // Defaults from hdr_light.wgsl overrides.
  expect(kHdrWriteLightDefault == false, "HDR_WRITE_LIGHT default false");
  expect(kFrameLinearDefault == false, "FRAME_LINEAR default false");

  // LINEAR_FRAME format mirrors gfx::LINEAR_FRAME = Rgba16Float.
  expect(kLinearFrameFormat == VK_FORMAT_R16G16B16A16_SFLOAT,
         "LINEAR_FRAME is VK_FORMAT_R16G16B16A16_SFLOAT");

  // stores_linear mirrors gfx::linear_blend::stores_linear.
  expect(stores_linear(false, kLinearFrameFormat) == false, "stores_linear false when not linear");
  expect(stores_linear(true, VK_FORMAT_B8G8R8A8_UNORM) == false,
         "stores_linear false on unorm");
  expect(stores_linear(true, kLinearFrameFormat) == true,
         "stores_linear true only for linear float frame");

  // frame_constants mirrors gfx::linear_blend::frame_constants.
  {
    const auto c = frame_constants(VK_FORMAT_B8G8R8A8_UNORM, false);
    expect(c.size() == 2, "frame_constants size");
    expect(c[0].name == "HDR_WRITE_LIGHT" && nearly_equal(c[0].value, 0.0),
           "frame_constants unorm HDR_WRITE_LIGHT 0");
    expect(c[1].name == "FRAME_LINEAR" && nearly_equal(c[1].value, 0.0),
           "frame_constants unorm linear off FRAME_LINEAR 0");
  }
  {
    const auto c = frame_constants(kLinearFrameFormat, false);
    expect(c[0].name == "HDR_WRITE_LIGHT" && nearly_equal(c[0].value, 1.0),
           "frame_constants linear frame HDR_WRITE_LIGHT 1");
    expect(c[1].name == "FRAME_LINEAR" && nearly_equal(c[1].value, 0.0),
           "frame_constants linear frame gamma FRAME_LINEAR 0");
  }
  {
    const auto c = frame_constants(kLinearFrameFormat, true);
    expect(c[0].name == "HDR_WRITE_LIGHT" && nearly_equal(c[0].value, 1.0),
           "frame_constants linear frame HDR_WRITE_LIGHT 1 with linear blend");
    expect(c[1].name == "FRAME_LINEAR" && nearly_equal(c[1].value, 1.0),
           "frame_constants linear blend FRAME_LINEAR 1");
  }

  // stored_clear mirrors gfx::linear_blend::stored_clear.
  {
    const LinearColor gamma{0.5, 0.25, 0.125, 0.75};
    const LinearColor same = stored_clear(gamma, false);
    expect(nearly_equal(same.r, 0.5) && nearly_equal(same.g, 0.25) &&
               nearly_equal(same.b, 0.125) && nearly_equal(same.a, 0.75),
           "stored_clear gamma unchanged when not linear");
    const LinearColor lin = stored_clear(gamma, true);
    expect(nearly_equal(lin.r, std::pow(0.5, 2.2)) && nearly_equal(lin.g, std::pow(0.25, 2.2)) &&
               nearly_equal(lin.b, std::pow(0.125, 2.2)) && nearly_equal(lin.a, 0.75),
           "stored_clear decodes gamma with pow 2.2, keeps alpha");
  }

  // frame_stored / frame_gamma mirror hdr_light.wgsl.
  {
    const Vec4 c{0.5F, 0.25F, 0.125F, 0.8F};
    expect(vec4_near(frame_stored(c, false), c), "frame_stored gamma frame identity");
    expect(vec4_near(frame_gamma(c, false), c), "frame_gamma gamma frame identity");
    const Vec4 stored = frame_stored(c, true);
    expect(vec4_near(stored, {std::pow(0.5F, 2.2F), std::pow(0.25F, 2.2F), std::pow(0.125F, 2.2F), 0.8F}),
           "frame_stored linear frame applies pow 2.2");
    const Vec4 roundtrip = frame_gamma(stored, true);
    expect(vec4_near(roundtrip, c, 1e-4F), "frame_gamma inverts frame_stored");
  }

  // hdr_quantized_mark mirrors WGSL round(saturate(mark)*255)/255.
  expect(nearly_equal(hdr_quantized_mark(0.0F), 0.0F), "hdr_quantized_mark 0");
  expect(nearly_equal(hdr_quantized_mark(1.0F), 1.0F), "hdr_quantized_mark 1");
  expect(nearly_equal(hdr_quantized_mark(-1.0F), 0.0F), "hdr_quantized_mark clamps low");
  expect(nearly_equal(hdr_quantized_mark(2.0F), 1.0F), "hdr_quantized_mark clamps high");
  expect(nearly_equal(hdr_quantized_mark(0.5F), std::nearbyint(0.5F * 255.0F) / 255.0F),
         "hdr_quantized_mark uses round-half-to-even semantics");

  // hdr_mark_light contract properties from WGSL.
  {
    const Vec4 settings{4.0F, 1.5F, 1.0F, 0.0F}; // peak, scene, world, debug
    const Vec4 lifts{0.5F, 1.0F, 2.0F, 3.0F};
    // Marked pixel (a < 1) clips at white before lift when world shows.
    const Lit marked = hdr_mark_light({1.2F, 0.8F, 0.5F}, 0.9F, true, false, settings, lifts);
    const Lit clipped = hdr_mark_light({1.0F, 0.8F, 0.5F}, 0.9F, true, false, settings, lifts);
    // The over-1 channel should be clipped to 1 before lighting when mark != 1.0.
    expect(marked.light.r <= clipped.light.r + 1e-4F, "marked over-1 clipped before lift");
    expect(!marked.lifted, "HDR lighting band not marked lifted");

    // Unmarked alpha==1 on float frame shows light as written (no clip to 1 before pow).
    const Lit unmarked = hdr_mark_light({1.2F, 0.8F, 0.5F}, 1.0F, true, false, settings, lifts);
    expect(unmarked.light.r > clipped.light.r, "unmarked alpha 1 preserves over-1 light");

    // Light source tier lifts and marks lifted.
    const Lit source = hdr_mark_light({0.8F, 0.8F, 0.8F}, 0.0F, true, false, settings, lifts);
    expect(source.lifted, "light source tier is lifted");
    const Lit no_source = hdr_mark_light({0.8F, 0.8F, 0.8F}, 1.0F, true, false, settings, lifts);
    expect(!no_source.lifted, "unmarked pixel not lifted");

    // Eased caps at peak.
    const Lit eased = hdr_mark_light({2.0F, 2.0F, 2.0F}, 0.0F, true, true, settings, lifts);
    expect(eased.light.r <= settings.r + 1e-4F && eased.light.g <= settings.r + 1e-4F &&
               eased.light.b <= settings.r + 1e-4F,
           "eased light capped at peak");
  }

  // hdr_written mirrors WGSL: pow(hdr_mark_light(..., eased=false, lifts=gains-1).light, 1/2.2)
  {
    const Vec4 settings{4.0F, 1.5F, 1.0F, 0.0F};
    const Vec4 gains{1.5F, 2.0F, 3.0F, 4.0F};
    const Vec3 out = hdr_written({0.8F, 0.9F, 0.7F}, 1.0F, settings, gains);
    const Vec4 lifts{gains.r - 1.0F, gains.g - 1.0F, gains.b - 1.0F, gains.a - 1.0F};
    const Lit lit = hdr_mark_light({0.8F, 0.9F, 0.7F}, hdr_quantized_mark(1.0F), true, false,
                                   settings, lifts);
    const Vec3 expected = {std::pow(std::max(lit.light.r, 0.0F), 1.0F / 2.2F),
                           std::pow(std::max(lit.light.g, 0.0F), 1.0F / 2.2F),
                           std::pow(std::max(lit.light.b, 0.0F), 1.0F / 2.2F)};
    expect(vec3_near(out, expected), "hdr_written matches WGSL formula");
  }

  // WGSL contract tokens present in embedded source.
  const std::string_view wgsl = kHdrLightWgsl;
  expect(wgsl.find("override HDR_WRITE_LIGHT: bool = false;") != std::string_view::npos,
         "wgsl has HDR_WRITE_LIGHT default");
  expect(wgsl.find("override FRAME_LINEAR: bool = false;") != std::string_view::npos,
         "wgsl has FRAME_LINEAR default");
  expect(wgsl.find("fn frame_stored(c: vec4<f32>) -> vec4<f32>") != std::string_view::npos,
         "wgsl has frame_stored");
  expect(wgsl.find("fn frame_gamma(c: vec4<f32>) -> vec4<f32>") != std::string_view::npos,
         "wgsl has frame_gamma");
  expect(wgsl.find("struct Lit {") != std::string_view::npos, "wgsl has Lit struct");
  expect(wgsl.find("fn hdr_mark_light(") != std::string_view::npos, "wgsl has hdr_mark_light");
  expect(wgsl.find("fn hdr_quantized_mark(mark: f32) -> f32") != std::string_view::npos,
         "wgsl has hdr_quantized_mark");
  expect(wgsl.find("fn hdr_written(") != std::string_view::npos, "wgsl has hdr_written");
  expect(wgsl.find("pow(max(c.rgb, vec3(0.0)), vec3(2.2))") != std::string_view::npos,
         "wgsl frame_stored uses pow 2.2");
  expect(wgsl.find("pow(max(c.rgb, vec3(0.0)), vec3(1.0 / 2.2))") != std::string_view::npos,
         "wgsl frame_gamma uses inverse 2.2");

  // If the actual WGSL source is present relative to common test/build roots,
  // verify the embedded contract matches it exactly (normalized newlines).
  const char* candidates[] = {
      "crates/horizon-client-render/src/hdr_light.wgsl",
      "../crates/horizon-client-render/src/hdr_light.wgsl",
      "../../crates/horizon-client-render/src/hdr_light.wgsl",
      "../../../crates/horizon-client-render/src/hdr_light.wgsl",
      "../../../../crates/horizon-client-render/src/hdr_light.wgsl",
  };
  bool checked_file = false;
  for (const char* path : candidates) {
    const std::string disk = slurp(path);
    if (disk.empty()) continue;
    expect(normalize_newlines(disk) == normalize_newlines(std::string(wgsl)),
           "embedded WGSL matches crates/horizon-client-render/src/hdr_light.wgsl");
    checked_file = true;
    break;
  }
  if (!checked_file) {
    std::cerr << "WARN: hdr_light.wgsl not found relative to cwd; file parity check skipped\n";
  }

  if (failures == 0) {
    std::cout << "ok\n";
    return 0;
  }
  std::cerr << failures << " failure(s)\n";
  return 1;
}
