#include "facile/renderer/pack_runtime.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <vector>

int main() {
  using namespace facile::renderer::pack_runtime;

  // Noise resolution: Rust `post.config.noise_resolution.unwrap_or(256)`.
  if (resolve_noise_resolution(std::nullopt) != 256u) {
    std::cerr << "default noise resolution\n";
    return 1;
  }
  if (resolve_noise_resolution(std::optional<std::uint32_t>{64u}) != 64u) {
    std::cerr << "configured noise resolution\n";
    return 1;
  }

  // Rust `pack_post::noise`: size.min(device.limits().max_texture_dimension_2d).
  if (clamp_noise_size(512u, 256u) != 256u || clamp_noise_size(128u, 256u) != 128u ||
      clamp_noise_size(256u, 256u) != 256u) {
    std::cerr << "noise clamp\n";
    return 1;
  }

  {
    // Deterministic xorshift64 noise texels, faithful to Rust `pack_post::noise`.
    const auto texels = generate_noise_texels(1u, 4096u);
    const std::vector<std::uint8_t> expected{127u, 228u, 53u, 255u};
    if (texels != expected) {
      std::cerr << "noise texels size=1\n";
      return 1;
    }
  }
  {
    const auto texels = generate_noise_texels(2u, 4096u);
    const std::vector<std::uint8_t> expected{127u, 228u, 53u, 255u, 236u, 12u, 16u, 255u,
                                             135u, 54u, 52u, 255u, 158u, 111u, 30u, 255u};
    if (texels != expected) {
      std::cerr << "noise texels size=2\n";
      return 1;
    }
  }
  {
    // Clamped by max texture dimension before generation.
    const auto clamped = generate_noise_texels(4u, 2u);
    const auto direct = generate_noise_texels(2u, 4096u);
    if (clamped != direct) {
      std::cerr << "noise clamp before generation\n";
      return 1;
    }
  }
  {
    const auto texels = generate_noise_texels(3u, 4096u);
    if (texels.size() != 3u * 3u * 4u) {
      std::cerr << "noise texel count\n";
      return 1;
    }
    for (std::size_t i = 3; i < texels.size(); i += 4) {
      if (texels[i] != 255u) {
        std::cerr << "noise alpha\n";
        return 1;
      }
    }
  }

  // Buffer object runtime length resolution. Faithful to Rust
  // `pack_images::buffer_size` and `BufferObject::size`.
  if (buffer_object_size(BufferObjectBytes{0u}, {1u, 1u}) != 16u) {
    std::cerr << "buffer minimum size\n";
    return 1;
  }
  {
    // Rust test: a_buffer_is_at_least_its_shaders_block
    if (buffer_size(BufferObjectBytes{40u}, {1u, 1u}, 48u) != 48u) {
      std::cerr << "buffer least\n";
      return 1;
    }
    if (buffer_size(BufferObjectBytes{40980u}, {1u, 1u}, 40992u) != 40992u) {
      std::cerr << "buffer least large\n";
      return 1;
    }
    if (buffer_size(BufferObjectBytes{100u}, {1u, 1u}, 48u) != 100u) {
      std::cerr << "buffer declared larger\n";
      return 1;
    }
    if (buffer_size(BufferObjectBytes{41u}, {1u, 1u}, 0u) != 44u) {
      std::cerr << "buffer multiple of 4\n";
      return 1;
    }
    const BufferObject per_pixel = BufferObjectPerPixel{4u, {0.5f, 0.5f}};
    if (buffer_size(per_pixel, {10u, 10u}, 64u) != 100u) {
      std::cerr << "per-pixel least\n";
      return 1;
    }
    if (buffer_size(per_pixel, {4u, 4u}, 64u) != 64u) {
      std::cerr << "per-pixel declared smaller\n";
      return 1;
    }
  }
  {
    // File-backed buffer uses declared bytes, like Rust BufferObject::File.
    if (buffer_object_size(BufferObjectFile{24u, {1u, 2u, 3u}}, {1920u, 1080u}) != 24u) {
      std::cerr << "file buffer size\n";
      return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
