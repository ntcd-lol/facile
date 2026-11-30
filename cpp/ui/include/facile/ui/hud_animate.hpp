#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace facile::ui::hud {

// What an animated sprite shows: `frame`, mixed `millis` thousandths of the
// way towards `next` (0 for a single frame).
struct FrameBlend {
  std::size_t frame = 0;
  std::size_t next = 0;
  std::uint32_t millis = 0;

  [[nodiscard]] bool operator==(const FrameBlend&) const = default;
};

// SpriteContents.AnimationState-style blend decision: an interpolating clip
// mixes frame with next by (sub_frame/time * 1000) thousandths; others show the frame.
[[nodiscard]] inline FrameBlend blend_sample(std::size_t frame, std::size_t next_frame,
                                             bool interpolates,
                                             std::uint32_t interpolation_millis) {
  if (interpolates && interpolation_millis > 0 && next_frame != frame) {
    return FrameBlend{frame, next_frame, interpolation_millis};
  }
  return FrameBlend{frame, frame, 0};
}

// Nearest-resample a square RGBA8 frame to width x height, like SpriteAnimation::resized_pixels.
[[nodiscard]] inline std::vector<std::uint8_t> resized_pixels(const std::uint8_t* source,
                                                              std::size_t source_len,
                                                              std::uint32_t width,
                                                              std::uint32_t height) {
  const std::uint32_t side =
      static_cast<std::uint32_t>(static_cast<std::size_t>(std::sqrt(static_cast<double>(source_len / 4))));
  std::vector<std::uint8_t> out;
  out.resize(static_cast<std::size_t>(width) * height * 4);
  for (std::uint32_t y = 0; y < height; ++y) {
    for (std::uint32_t x = 0; x < width; ++x) {
      const std::size_t src_off =
          (static_cast<std::size_t>(y * side / height) * side + (x * side / width)) * 4;
      const std::size_t dst_off = (static_cast<std::size_t>(y) * width + x) * 4;
      for (int c = 0; c < 4; ++c) out[dst_off + c] = source[src_off + c];
    }
  }
  return out;
}

[[nodiscard]] inline std::vector<std::uint8_t> resized_pixels(const std::vector<std::uint8_t>& source,
                                                              std::uint32_t width,
                                                              std::uint32_t height) {
  return resized_pixels(source.data(), source.size(), width, height);
}

// Blend current and next RGBA8 frames by millis thousandths, like HudRenderer::animate.
[[nodiscard]] inline std::vector<std::uint8_t> blend_pixels(const std::vector<std::uint8_t>& current,
                                                            const std::vector<std::uint8_t>& next,
                                                            std::uint32_t millis) {
  const std::size_t n = std::min(current.size(), next.size());
  std::vector<std::uint8_t> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    const std::uint32_t a = current[i];
    const std::uint32_t b = next[i];
    out[i] = static_cast<std::uint8_t>((a * (1000u - millis) + b * millis + 500u) / 1000u);
  }
  return out;
}

// Deterministic frame selection for a HUD sprite animation: returns the blended
// pixel buffer for the chosen frame, or an empty buffer if the state is unchanged.
struct AnimateFrameResult {
  FrameBlend blend{};
  bool changed = false;
  std::vector<std::uint8_t> pixels;
};

[[nodiscard]] inline AnimateFrameResult animate_frame(
    FrameBlend previous, bool has_previous, FrameBlend blend, const std::uint8_t* frame_pixels,
    std::size_t frame_len, const std::uint8_t* next_pixels, std::size_t next_len,
    std::uint32_t width, std::uint32_t height) {
  if (has_previous && blend == previous) return AnimateFrameResult{blend, false, {}};
  AnimateFrameResult r;
  r.blend = blend;
  r.changed = true;
  if (blend.millis == 0) {
    r.pixels = resized_pixels(frame_pixels, frame_len, width, height);
  } else {
    auto cur = resized_pixels(frame_pixels, frame_len, width, height);
    auto nxt = resized_pixels(next_pixels, next_len, width, height);
    r.pixels = blend_pixels(cur, nxt, blend.millis);
  }
  return r;
}

}  // namespace facile::ui::hud
