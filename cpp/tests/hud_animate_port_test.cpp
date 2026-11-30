#include "facile/ui/hud_animate.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

int main() {
  using namespace facile::ui::hud;

  // blend_sample: interpolating clips mix by millis; same/zero/uninterpolated show frame.
  if (blend_sample(1, 2, true, 250) != FrameBlend{1, 2, 250}) {
    std::cerr << "blend interpolate\n";
    return 1;
  }
  if (blend_sample(1, 1, true, 250) != FrameBlend{1, 1, 0} ||
      blend_sample(1, 2, false, 250) != FrameBlend{1, 1, 0} ||
      blend_sample(1, 2, true, 0) != FrameBlend{1, 1, 0}) {
    std::cerr << "blend no-mix\n";
    return 1;
  }

  // resized_pixels: nearest-resample a square RGBA8 frame.
  // 2x2: (0,0)=red, (1,0)=green, (0,1)=blue, (1,1)=white
  const std::vector<std::uint8_t> src{
      255, 0, 0, 255,  0, 255, 0, 255,
      0, 0, 255, 255,  255, 255, 255, 255,
  };
  auto r = resized_pixels(src, 4, 4);
  if (r.size() != 64) { std::cerr << "resized size\n"; return 1; }
  // (0,0) maps to src(0,0)=red, (3,3) maps to src(1,1)=white
  if (r[0] != 255 || r[1] != 0 || r[2] != 0 || r[3] != 255) {
    std::cerr << "resized top-left\n";
    return 1;
  }
  const std::size_t br = (3u * 4 + 3) * 4;
  if (r[br] != 255 || r[br + 1] != 255 || r[br + 2] != 255) {
    std::cerr << "resized bottom-right\n";
    return 1;
  }

  // blend_pixels: (a*(1000-millis)+b*millis+500)/1000 per channel.
  const std::vector<std::uint8_t> a{0, 100, 200, 255};
  const std::vector<std::uint8_t> b{200, 0, 100, 255};
  auto half = blend_pixels(a, b, 500);
  if (half != std::vector<std::uint8_t>{100, 50, 150, 255}) {
    std::cerr << "blend half";
    for (auto v : half) std::cerr << ' ' << int(v);
    std::cerr << "\n";
    return 1;
  }
  auto full = blend_pixels(a, b, 1000);
  if (full != b) { std::cerr << "blend full\n"; return 1; }

  // animate_frame: unchanged state returns changed=false, else produces pixels.
  auto same = animate_frame(FrameBlend{0, 1, 250}, true, FrameBlend{0, 1, 250}, src.data(),
                            src.size(), src.data(), src.size(), 2, 2);
  if (same.changed || !same.pixels.empty()) {
    std::cerr << "animate unchanged\n";
    return 1;
  }
  auto changed = animate_frame(FrameBlend{0, 0, 0}, true, FrameBlend{0, 1, 500}, src.data(),
                               src.size(), src.data(), src.size(), 2, 2);
  if (!changed.changed || changed.pixels.size() != 16) {
    std::cerr << "animate changed\n";
    return 1;
  }
  auto single = animate_frame(FrameBlend{}, false, FrameBlend{0, 0, 0}, src.data(), src.size(),
                               src.data(), src.size(), 2, 2);
  if (!single.changed || single.pixels != src) {
    std::cerr << "animate single\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
