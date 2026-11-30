#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace facile::core::native_post {

// Shader API line, matching horizon_shader_api::Api.
enum class Api {
  V0_1,
  V0_2,
};

// The intermediate render target format for post passes: half-float RGBA.
inline constexpr std::string_view kIntermediateFormat = "Rgba16Float";

// What the renderer's own entries call where a stage's colours cross into and out of it:
// as they are under 0.1; under 0.2 vanilla's 2.2 power in, as the prelude's `horizon_decode`,
// and out as the frame stores them: encoded, as `horizon_encode`, or where the frame holds
// linear light (`linear`, `[frame] blend = "linear"`) as they are. The shadow pass has no
// prelude, so these stand alone.
[[nodiscard]] inline std::string line_helpers(Api api, bool linear) {
  switch (api) {
  case Api::V0_1:
    return "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> { return c; }\n"
           "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> { return c; }\n";
  case Api::V0_2:
    if (!linear) {
      return "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
             "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
             "}\n"
             "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> {\n"
             "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));\n"
             "}\n";
    }
    return "fn horizon_line_in(c: vec3<f32>) -> vec3<f32> {\n"
           "    return pow(select(vec3<f32>(0.0), c, c > vec3<f32>(0.0)), vec3<f32>(2.2));\n"
           "}\n"
           "fn horizon_line_out(c: vec3<f32>) -> vec3<f32> { return c; }\n";
  }
  return {};
}

// Vanilla's gamma colour channel in linear light (0.2's decode; negatives and NaN made 0).
[[nodiscard]] inline float decoded_channel(float value) {
  return value > 0.0F ? std::pow(value, 2.2F) : 0.0F;
}

// Vanilla's gamma colour `c` in linear light (0.2's decode; negatives and NaN made 0).
[[nodiscard]] inline std::array<float, 3> decoded(std::array<float, 3> c) {
  return {decoded_channel(c[0]), decoded_channel(c[1]), decoded_channel(c[2])};
}

// The WGSL source of 0.2's decoding copy: a picture of the frame into linear light in
// `INTERMEDIATE`, of the same size, alpha 1 (`scene_color`, `opaque_color`, the mirror).
// A frame of vanilla's gamma is decoded; one that holds linear light (`linear`) is copied as
// it is.
[[nodiscard]] inline std::string decoder_wgsl_source(bool linear) {
  const std::string_view read = linear ? "c" : "horizon_line_in(c)";
  return line_helpers(Api::V0_2, false) +
         std::string("@group(0) @binding(0) var horizon_from: texture_2d<f32>;\n"
                     "@vertex fn horizon_vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {\n"
                     "    return vec4<f32>(vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);\n"
                     "}\n"
                     "@fragment fn horizon_fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {\n"
                     "    let c = textureLoad(horizon_from, vec2<i32>(p.xy), 0).rgb;\n"
                     "    return vec4<f32>(") +
         std::string(read) + ", 1.0);\n"
                             "}\n";
}

// 0.2's decoding copy: a picture of the frame into linear light in `INTERMEDIATE`, of the same
// size, alpha 1 (`scene_color`, `opaque_color`, the mirror). A frame of vanilla's gamma is
// decoded; one that holds linear light (`linear`) is copied as it is.
//
// GPU execution is stubbed in this parity module; the shader source and format/linear behavior
// are preserved exactly.
struct Decoder {
  bool linear = false;
  std::string source;
  std::string_view format = kIntermediateFormat;

  explicit Decoder(bool linear_value = false)
      : linear(linear_value), source(decoder_wgsl_source(linear_value)) {}

  [[nodiscard]] const std::string& wgsl_source() const { return source; }
};

} // namespace facile::core::native_post
