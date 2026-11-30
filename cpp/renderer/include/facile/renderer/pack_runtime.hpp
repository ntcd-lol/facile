#pragma once

// Deterministic shader-pack runtime/parsing logic ported from Horizon's
// Rust shader pack runtime:
// - crates/horizon-client-render/src/gfx/pack_post.rs (noise resolution/default,
//   noise texel generation)
// - crates/horizon-client-render/src/gfx/pack_images.rs (buffer object runtime
//   length/size resolution)
//
// This module is GPU-independent: it models the deterministic size and texel
// calculations that feed the shader-pack runtime.

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <variant>
#include <vector>

namespace facile::renderer::pack_runtime {

[[nodiscard]] inline std::uint64_t saturating_mul_u64(std::uint64_t a, std::uint64_t b) {
  if (a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a) {
    return std::numeric_limits<std::uint64_t>::max();
  }
  return a * b;
}

[[nodiscard]] inline std::uint64_t next_multiple_of_u64(std::uint64_t value,
                                                        std::uint64_t multiple) {
  if (multiple == 0) {
    return value;
  }
  const std::uint64_t remainder = value % multiple;
  return remainder == 0 ? value : value + (multiple - remainder);
}

// `noiseTextureResolution`: the side of the `noisetex` Horizon makes when the
// pack gives none. Rust: `post.config.noise_resolution.unwrap_or(256)`.
[[nodiscard]] inline std::uint32_t resolve_noise_resolution(
    std::optional<std::uint32_t> configured) {
  return configured.value_or(256u);
}

// Rust `pack_post::noise`: `let size = size.min(device.limits().max_texture_dimension_2d);`
[[nodiscard]] inline std::uint32_t clamp_noise_size(
    std::uint32_t size, std::uint32_t max_texture_dimension_2d) {
  return size < max_texture_dimension_2d ? size : max_texture_dimension_2d;
}

// Deterministic `noisetex` texels, faithful to Rust `pack_post::noise`:
// xorshift64 state `0x2545_f491_4f6c_dd1d`, RGBA8, alpha always 255.
[[nodiscard]] inline std::vector<std::uint8_t> generate_noise_texels(
    std::uint32_t size, std::uint32_t max_texture_dimension_2d) {
  const std::uint32_t clamped = clamp_noise_size(size, max_texture_dimension_2d);
  const std::size_t texel_count =
      static_cast<std::size_t>(clamped) * static_cast<std::size_t>(clamped) * 4u;
  std::vector<std::uint8_t> texels(texel_count);
  std::uint64_t state = 0x2545f4914f6cdd1dULL;
  for (std::size_t i = 0; i < texel_count; ++i) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    if (i % 4 == 3) {
      texels[i] = 255u;
    } else {
      texels[i] = static_cast<std::uint8_t>(state >> 56);
    }
  }
  return texels;
}

// `bufferObject.<n>`: an SSBO's size in bytes, or bytes per pixel of the
// render size scaled. Faithful to `horizon_shaders::post::BufferObject` as
// used by `pack_images::buffer_size`.
struct BufferObjectBytes {
  std::uint64_t bytes = 0;
};

struct BufferObjectPerPixel {
  std::uint64_t bytes = 0;
  std::array<float, 2> scale{1.0f, 1.0f};
};

struct BufferObjectFile {
  std::uint64_t bytes = 0;
  // Path/data are preserved for parity with Rust's shape; size resolution uses
  // only `bytes`, as in Rust `BufferObject::size`.
  std::vector<std::uint8_t> data;
};

using BufferObject = std::variant<BufferObjectBytes, BufferObjectPerPixel, BufferObjectFile>;

[[nodiscard]] inline std::uint64_t buffer_object_size(const BufferObject& object,
                                                      std::array<std::uint32_t, 2> render) {
  std::uint64_t value = 0;
  if (const auto* bytes = std::get_if<BufferObjectBytes>(&object)) {
    value = bytes->bytes;
  } else if (const auto* per_pixel = std::get_if<BufferObjectPerPixel>(&object)) {
    const std::uint64_t w =
        static_cast<std::uint64_t>(static_cast<float>(render[0]) * per_pixel->scale[0]);
    const std::uint64_t h =
        static_cast<std::uint64_t>(static_cast<float>(render[1]) * per_pixel->scale[1]);
    value = saturating_mul_u64(saturating_mul_u64(per_pixel->bytes, w), h);
  } else if (const auto* file = std::get_if<BufferObjectFile>(&object)) {
    value = file->bytes;
  }
  return value < 16u ? 16u : value;
}

// Rust `pack_images::buffer_size`: size declared, or more when a shader binds it
// as a larger block (`least`), rounded up to a multiple of 4.
[[nodiscard]] inline std::uint64_t buffer_size(const BufferObject& object,
                                               std::array<std::uint32_t, 2> render,
                                               std::uint64_t least) {
  const std::uint64_t resolved = buffer_object_size(object, render);
  return next_multiple_of_u64(resolved < least ? least : resolved, 4u);
}

}  // namespace facile::renderer::pack_runtime
