#include "facile/core/native_post.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

namespace {

using facile::core::native_post::Api;
using facile::core::native_post::Decoder;
using facile::core::native_post::decoded;
using facile::core::native_post::decoded_channel;
using facile::core::native_post::decoder_wgsl_source;
using facile::core::native_post::kIntermediateFormat;
using facile::core::native_post::line_helpers;

bool expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    return false;
  }
  return true;
}

bool expect_eq_u32(std::uint32_t actual, std::uint32_t expected, std::string_view message) {
  if (actual != expected) {
    std::cerr << "FAIL: " << message << ": expected " << expected << ", got " << actual << '\n';
    return false;
  }
  return true;
}

bool expect_eq_str(const std::string& actual, std::string_view expected, std::string_view message) {
  if (actual != expected) {
    std::cerr << "FAIL: " << message << "\n--- expected ---\n"
              << expected << "\n--- actual ---\n"
              << actual << '\n';
    return false;
  }
  return true;
}

[[nodiscard]] std::uint32_t f32_bits(float value) { return std::bit_cast<std::uint32_t>(value); }

bool test_format_constant() {
  bool ok = true;
  ok &= expect(kIntermediateFormat == "Rgba16Float", "INTERMEDIATE format is Rgba16Float");
  return ok;
}

bool test_line_helpers_v01() {
  bool ok = true;
  const std::string expected =
      "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> { return c; }\n"
      "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> { return c; }\n";
  ok &= expect_eq_str(line_helpers(Api::V0_1, false), expected, "v0.1 linear=false");
  ok &= expect_eq_str(line_helpers(Api::V0_1, true), expected, "v0.1 linear=true ignores flag");
  return ok;
}

bool test_line_helpers_v02_gamma() {
  bool ok = true;
  const std::string expected =
      "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
      "}\n"
      "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));\n"
      "}\n";
  ok &= expect_eq_str(line_helpers(Api::V0_2, false), expected, "v0.2 gamma frame");
  return ok;
}

bool test_line_helpers_v02_linear() {
  bool ok = true;
  const std::string expected =
      "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
      "}\n"
      "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> { return c; }\n";
  ok &= expect_eq_str(line_helpers(Api::V0_2, true), expected, "v0.2 linear frame");
  return ok;
}

bool test_decoded_channel() {
  bool ok = true;
  ok &= expect_eq_u32(f32_bits(decoded_channel(0.0F)), f32_bits(0.0F), "decoded(0)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(-1.0F)), f32_bits(0.0F), "decoded(-1)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(-0.0F)), f32_bits(0.0F), "decoded(-0)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(std::numeric_limits<float>::quiet_NaN())),
                      f32_bits(0.0F), "decoded(NaN)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(std::numeric_limits<float>::infinity())),
                      f32_bits(std::pow(std::numeric_limits<float>::infinity(), 2.2F)),
                      "decoded(inf)");
  // Exact values from the Rust logic: powf(2.2).
  ok &= expect_eq_u32(f32_bits(decoded_channel(1.0F)), f32_bits(1.0F), "decoded(1)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(0.5F)), f32_bits(std::pow(0.5F, 2.2F)),
                      "decoded(0.5)");
  ok &= expect_eq_u32(f32_bits(decoded_channel(0.8F)), f32_bits(std::pow(0.8F, 2.2F)),
                      "decoded(0.8)");
  return ok;
}

bool test_decoded_color() {
  bool ok = true;
  const auto c = decoded({0.8F, 0.4F, -0.2F});
  ok &= expect_eq_u32(f32_bits(c[0]), f32_bits(std::pow(0.8F, 2.2F)), "decoded rgb r");
  ok &= expect_eq_u32(f32_bits(c[1]), f32_bits(std::pow(0.4F, 2.2F)), "decoded rgb g");
  ok &= expect_eq_u32(f32_bits(c[2]), f32_bits(0.0F), "decoded rgb b negative");
  return ok;
}

bool test_decoder_wgsl_source_gamma() {
  bool ok = true;
  const std::string expected =
      "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
      "}\n"
      "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));\n"
      "}\n"
      "@group(0) @binding(0) var horizon_from: texture_2d<f32>;\n"
      "@vertex fn horizon_vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {\n"
      "    return vec4<f32>(vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n"
      "@fragment fn horizon_fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {\n"
      "    let c = textureLoad(horizon_from, vec2<i32>(p.xy), 0).rgb;\n"
      "    return vec4<f32>(horizon_line_in(c), 1.0);\n"
      "}\n";
  ok &= expect_eq_str(decoder_wgsl_source(false), expected, "decoder source gamma frame");
  return ok;
}

bool test_decoder_wgsl_source_linear() {
  bool ok = true;
  const std::string expected =
      "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
      "}\n"
      "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> {\n"
      "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));\n"
      "}\n"
      "@group(0) @binding(0) var horizon_from: texture_2d<f32>;\n"
      "@vertex fn horizon_vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {\n"
      "    return vec4<f32>(vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n"
      "@fragment fn horizon_fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {\n"
      "    let c = textureLoad(horizon_from, vec2<i32>(p.xy), 0).rgb;\n"
      "    return vec4<f32>(c, 1.0);\n"
      "}\n";
  ok &= expect_eq_str(decoder_wgsl_source(true), expected, "decoder source linear frame");
  return ok;
}

bool test_decoder_struct() {
  bool ok = true;
  const Decoder gamma(false);
  ok &= expect(!gamma.linear, "decoder gamma linear flag");
  ok &= expect(gamma.format == kIntermediateFormat, "decoder gamma format");
  ok &= expect_eq_str(gamma.wgsl_source(), decoder_wgsl_source(false), "decoder gamma source");

  const Decoder linear(true);
  ok &= expect(linear.linear, "decoder linear flag");
  ok &= expect(linear.format == kIntermediateFormat, "decoder linear format");
  ok &= expect_eq_str(linear.wgsl_source(), decoder_wgsl_source(true), "decoder linear source");

  // Decoder always uses V0_2 false line helpers as prelude (matches Rust Decoder::new).
  const std::string gamma_source = gamma.wgsl_source();
  const std::string linear_source = linear.wgsl_source();
  ok &= expect(gamma_source.find("horizon_line_out(c: vec3<f32>) -> vec3<f32> {\n"
                                 "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));") !=
                   std::string::npos,
               "decoder prelude keeps gamma encode helper");
  ok &= expect(linear_source.find("return vec4<f32>(c, 1.0);") != std::string::npos,
               "linear decoder copies as-is");
  ok &= expect(gamma_source.find("return vec4<f32>(horizon_line_in(c), 1.0);") != std::string::npos,
               "gamma decoder decodes");
  return ok;
}

} // namespace

int main() {
  bool ok = true;
  ok &= test_format_constant();
  ok &= test_line_helpers_v01();
  ok &= test_line_helpers_v02_gamma();
  ok &= test_line_helpers_v02_linear();
  ok &= test_decoded_channel();
  ok &= test_decoded_color();
  ok &= test_decoder_wgsl_source_gamma();
  ok &= test_decoder_wgsl_source_linear();
  ok &= test_decoder_struct();

  if (!ok)
    return 1;
  std::cout << "ok native_post_port\n";
  return 0;
}
