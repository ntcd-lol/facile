#pragma once

// Port of crates/horizon-client-render/src/mipmap.rs: MipmapGenerator, the
// mip levels of a sprite. Cutout textures keep the alpha-test coverage of
// their base level at every level (scaleAlphaToCoverage), so thin cutout
// edges do not erode into gaps with distance; colours average in linear light
// (ARGB.meanLinear).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

#include "facile/core/jmath.hpp"

namespace facile::core::texture_mipmap {

enum class Strategy : std::uint8_t {
  Auto,
  Mean,
  Cutout,
  StrictCutout,
  DarkCutout,
};

[[nodiscard]] inline Strategy parse_strategy(const char* name) {
  if (name == nullptr) return Strategy::Auto;
  auto eq = [](const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
      if (*a != *b) return false;
    }
    return *a == *b;
  };
  if (eq(name, "auto")) return Strategy::Auto;
  if (eq(name, "mean")) return Strategy::Mean;
  if (eq(name, "cutout")) return Strategy::Cutout;
  if (eq(name, "strict_cutout")) return Strategy::StrictCutout;
  if (eq(name, "dark_cutout")) return Strategy::DarkCutout;
  return Strategy::Auto;
}

struct Settings {
  // Original square frame edge, before fitting the sprite into the array.
  // Zero means the supplied image is already at its native size.
  std::uint32_t native_size = 0;
  Strategy strategy = Strategy::Auto;
  float alpha_cutoff_bias = 0.0f;
  bool has_transparent = false;
  bool item = false;
  bool dither_cutouts = false;
};

struct Image {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::vector<std::array<std::uint8_t, 4>> pixels;

  [[nodiscard]] bool operator==(const Image&) const = default;

  [[nodiscard]] Image resized(std::uint32_t size) const {
    Image out;
    out.width = size;
    out.height = size;
    out.pixels.resize(static_cast<std::size_t>(size) * size);
    for (std::uint32_t i = 0; i < size * size; ++i) {
      const std::uint32_t x = i % size * width / size;
      const std::uint32_t y = i / size * height / size;
      out.pixels[i] = get(x, y);
    }
    return out;
  }

  [[nodiscard]] std::array<std::uint8_t, 4> get(std::uint32_t x, std::uint32_t y) const {
    return pixels[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * width];
  }

  void set(std::uint32_t x, std::uint32_t y, std::array<std::uint8_t, 4> p) {
    pixels[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * width] = p;
  }
};

namespace detail {

[[nodiscard]] inline const std::array<std::uint16_t, 256>& srgb_to_linear() {
  static const std::array<std::uint16_t, 256> table = [] {
    std::array<std::uint16_t, 256> t{};
    for (int i = 0; i < 256; ++i) {
      const float x = static_cast<float>(i) / 255.0f;
      const float linear =
          x >= 0.04045f
              ? static_cast<float>(std::pow((static_cast<double>(x) + 0.055) / 1.055, 2.4))
              : x / 12.92f;
      t[static_cast<std::size_t>(i)] =
          static_cast<std::uint16_t>(jmath::round_f32(linear * 1023.0f));
    }
    return t;
  }();
  return table;
}

[[nodiscard]] inline const std::array<std::uint8_t, 1024>& linear_to_srgb() {
  static const std::array<std::uint8_t, 1024> table = [] {
    std::array<std::uint8_t, 1024> t{};
    for (int i = 0; i < 1024; ++i) {
      const float x = static_cast<float>(i) / 1023.0f;
      const float srgb =
          x >= 0.0031308f
              ? static_cast<float>(1.055 * std::pow(static_cast<double>(x), 0.4166666666666667) - 0.055)
              : 12.92f * x;
      t[static_cast<std::size_t>(i)] =
          static_cast<std::uint8_t>(jmath::round_f32(srgb * 255.0f));
    }
    return t;
  }();
  return table;
}

[[nodiscard]] inline float alpha_float(std::array<std::uint8_t, 4> p) {
  return static_cast<float>(p[3]) / 255.0f;
}

[[nodiscard]] inline float alpha_test_coverage(const Image& image, float alpha_ref, float alpha_scale) {
  const auto width = static_cast<std::int32_t>(image.width);
  const auto height = static_cast<std::int32_t>(image.height);
  if (width <= 1 || height <= 1) return 0.0f;
  float coverage = 0.0f;
  auto a = [&](std::int32_t x, std::int32_t y) {
    return std::clamp(
        alpha_float(image.get(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y))) * alpha_scale, 0.0f,
        1.0f);
  };
  for (std::int32_t y = 0; y < height - 1; ++y) {
    for (std::int32_t x = 0; x < width - 1; ++x) {
      const float a00 = a(x, y);
      const float a10 = a(x + 1, y);
      const float a01 = a(x, y + 1);
      const float a11 = a(x + 1, y + 1);
      float texel = 0.0f;
      for (int sy = 0; sy < 4; ++sy) {
        const float fy = (static_cast<float>(sy) + 0.5f) / 4.0f;
        for (int sx = 0; sx < 4; ++sx) {
          const float fx = (static_cast<float>(sx) + 0.5f) / 4.0f;
          const float alpha = a00 * (1.0f - fx) * (1.0f - fy) + a10 * fx * (1.0f - fy) +
                              a01 * (1.0f - fx) * fy + a11 * fx * fy;
          if (alpha > alpha_ref) texel += 1.0f;
        }
      }
      coverage += texel / 16.0f;
    }
  }
  return coverage / static_cast<float>((width - 1) * (height - 1));
}

inline void scale_alpha_to_coverage(Image& image, float desired, float alpha_ref, float bias) {
  float min_scale = 0.0f;
  float max_scale = 4.0f;
  float scale = 1.0f;
  float best_scale = 1.0f;
  float best_error = std::numeric_limits<float>::max();
  for (int i = 0; i < 5; ++i) {
    const float current = alpha_test_coverage(image, alpha_ref, scale);
    const float error = std::abs(current - desired);
    if (error < best_error) {
      best_error = error;
      best_scale = scale;
    }
    if (current < desired) {
      min_scale = scale;
    } else if (current > desired) {
      max_scale = scale;
    } else {
      break;
    }
    scale = (min_scale + max_scale) * 0.5f;
  }
  for (auto& p : image.pixels) {
    const float alpha = std::clamp(alpha_float(p) * best_scale + bias + 0.025f, 0.0f, 1.0f);
    p[3] = static_cast<std::uint8_t>(std::floor(alpha * 255.0f));
  }
}

inline void solidify(Image& image) {
  const auto width = static_cast<std::int32_t>(image.width);
  const auto height = static_cast<std::int32_t>(image.height);
  const std::size_t n = image.pixels.size();
  std::vector<std::array<std::uint8_t, 4>> nearest(n, {0, 0, 0, 0});
  std::vector<std::int32_t> distance(n, std::numeric_limits<std::int32_t>::max());
  std::deque<std::size_t> queue;
  for (std::int32_t x = 0; x < width; ++x) {
    for (std::int32_t y = 0; y < height; ++y) {
      const std::size_t i = static_cast<std::size_t>(x + y * width);
      const auto p = image.pixels[i];
      if (p[3] != 0) {
        distance[i] = 0;
        nearest[i] = p;
        queue.push_back(i);
      }
    }
  }
  constexpr std::array<std::pair<std::int32_t, std::int32_t>, 4> dirs{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
  while (!queue.empty()) {
    const std::size_t i = queue.front();
    queue.pop_front();
    const std::int32_t x = static_cast<std::int32_t>(i % static_cast<std::size_t>(width));
    const std::int32_t y = static_cast<std::int32_t>(i / static_cast<std::size_t>(width));
    for (const auto [dx, dy] : dirs) {
      const std::int32_t nx = x + dx;
      const std::int32_t ny = y + dy;
      if (nx >= 0 && ny >= 0 && nx < width && ny < height) {
        const std::size_t j = static_cast<std::size_t>(nx + ny * width);
        if (distance[j] > distance[i] + 1) {
          distance[j] = distance[i] + 1;
          nearest[j] = nearest[i];
          queue.push_back(j);
        }
      }
    }
  }
  for (std::size_t i = 0; i < n; ++i) {
    auto& p = image.pixels[i];
    if (p[3] == 0) {
      const auto c = nearest[i];
      p = {c[0], c[1], c[2], 0};
    }
  }
}

inline void fill_empty_dark(Image& image) {
  std::array<std::uint8_t, 4> darkest{255, 255, 255, 255};
  std::int32_t min_brightness = std::numeric_limits<std::int32_t>::max();
  for (std::uint32_t x = 0; x < image.width; ++x) {
    for (std::uint32_t y = 0; y < image.height; ++y) {
      const auto p = image.get(x, y);
      if (p[3] != 0) {
        const std::int32_t brightness =
            static_cast<std::int32_t>(p[0]) + static_cast<std::int32_t>(p[1]) + static_cast<std::int32_t>(p[2]);
        if (brightness < min_brightness) {
          min_brightness = brightness;
          darkest = p;
        }
      }
    }
  }
  auto dark = [](std::uint8_t c) { return static_cast<std::uint8_t>(3 * static_cast<std::int32_t>(c) / 4); };
  const std::array<std::uint8_t, 4> fill{dark(darkest[0]), dark(darkest[1]), dark(darkest[2]), 0};
  for (auto& p : image.pixels) {
    if (p[3] == 0) p = fill;
  }
}

[[nodiscard]] inline std::array<std::uint8_t, 4> mean_linear(
    const std::array<std::array<std::uint8_t, 4>, 4>& c) {
  const auto& to_linear = srgb_to_linear();
  const auto& to_srgb = linear_to_srgb();
  auto channel = [&](std::size_t k) {
    std::uint32_t sum = 0;
    for (const auto& p : c) sum += to_linear[p[k]];
    return to_srgb[sum / 4];
  };
  std::uint32_t alpha = 0;
  for (const auto& p : c) alpha += p[3];
  return {channel(0), channel(1), channel(2), static_cast<std::uint8_t>(alpha / 4)};
}

[[nodiscard]] inline std::array<std::uint8_t, 4> darkened_alpha_blend(
    const std::array<std::array<std::uint8_t, 4>, 4>& c) {
  const auto& to_linear = srgb_to_linear();
  const auto& to_srgb = linear_to_srgb();
  auto linear = [&](std::uint8_t v) { return static_cast<float>(to_linear[v]) / 1023.0f; };
  std::array<float, 4> total{0.0f, 0.0f, 0.0f, 0.0f};
  for (const auto& p : c) {
    if (p[3] != 0) {
      total[3] += linear(p[3]);
      for (std::size_t k = 0; k < 3; ++k) total[k] += linear(p[k]);
    }
  }
  auto to_s = [&](float v) {
    return to_srgb[static_cast<std::size_t>(std::floor(v / 4.0f * 1023.0f))];
  };
  return {to_s(total[0]), to_s(total[1]), to_s(total[2]), to_s(total[3])};
}

inline constexpr std::uint32_t kDitheredCutoutSize = 64;

inline void dither_cutout_levels(std::vector<Image>& levels) {
  static constexpr std::array<std::array<float, 4>, 4> kBayer{{
      {{0.0f, 8.0f, 2.0f, 10.0f}},
      {{12.0f, 4.0f, 14.0f, 6.0f}},
      {{3.0f, 11.0f, 1.0f, 9.0f}},
      {{15.0f, 7.0f, 13.0f, 5.0f}},
  }};
  if (levels.empty()) return;
  std::size_t w = levels[0].width;
  std::size_t h = levels[0].height;
  std::vector<float> alpha(levels[0].pixels.size());
  for (std::size_t i = 0; i < alpha.size(); ++i) {
    alpha[i] = static_cast<float>(levels[0].pixels[i][3]) / 255.0f;
  }
  for (std::size_t li = 1; li < levels.size(); ++li) {
    Image& level = levels[li];
    const std::size_t nw = level.width;
    const std::size_t nh = level.height;
    std::vector<float> next(nw * nh, 0.0f);
    for (std::size_t y = 0; y < nh; ++y) {
      for (std::size_t x = 0; x < nw; ++x) {
        auto at = [&](std::size_t dx, std::size_t dy) {
          const std::size_t yy = std::min(y * 2 + dy, h - 1);
          const std::size_t xx = std::min(x * 2 + dx, w - 1);
          return alpha[yy * w + xx];
        };
        const float mean = (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1)) / 4.0f;
        next[y * nw + x] = mean;
        const float threshold = (kBayer[y % 4][x % 4] + 0.5f) / 16.0f;
        level.pixels[y * nw + x][3] = mean > threshold ? 255 : 0;
      }
    }
    alpha = std::move(next);
    w = nw;
    h = nh;
  }
}

[[nodiscard]] inline std::vector<Image> generate_native(Image base, std::uint32_t levels, Settings settings) {
  Strategy strategy = settings.strategy;
  if (strategy == Strategy::Auto) {
    strategy = settings.has_transparent ? Strategy::Cutout : Strategy::Mean;
  }
  if (!settings.item) {
    if (strategy == Strategy::Cutout || strategy == Strategy::StrictCutout) {
      solidify(base);
    } else if (strategy == Strategy::DarkCutout) {
      fill_empty_dark(base);
    }
  }
  const bool cutout =
      strategy == Strategy::Cutout || strategy == Strategy::StrictCutout || strategy == Strategy::DarkCutout;
  const float alpha_ref = strategy == Strategy::StrictCutout ? 0.3f : 0.5f;
  const float coverage = cutout ? alpha_test_coverage(base, alpha_ref, 1.0f) : 0.0f;
  std::vector<Image> out;
  out.push_back(std::move(base));
  for (std::uint32_t level = 1; level <= levels; ++level) {
    const Image& last = out.back();
    const std::uint32_t width = last.width >> 1;
    const std::uint32_t height = last.height >> 1;
    Image data;
    data.width = width;
    data.height = height;
    data.pixels.assign(static_cast<std::size_t>(width) * height, {0, 0, 0, 0});
    for (std::uint32_t x = 0; x < width; ++x) {
      for (std::uint32_t y = 0; y < height; ++y) {
        const std::array<std::array<std::uint8_t, 4>, 4> c{{
            last.get(x * 2, y * 2),
            last.get(x * 2 + 1, y * 2),
            last.get(x * 2, y * 2 + 1),
            last.get(x * 2 + 1, y * 2 + 1),
        }};
        const auto p = strategy == Strategy::DarkCutout ? darkened_alpha_blend(c) : mean_linear(c);
        data.set(x, y, p);
      }
    }
    if (cutout) {
      scale_alpha_to_coverage(data, coverage, alpha_ref, settings.alpha_cutoff_bias);
    }
    out.push_back(std::move(data));
  }
  if (settings.dither_cutouts && cutout && !out.empty() && out[0].width >= kDitheredCutoutSize) {
    dither_cutout_levels(out);
  }
  return out;
}

}  // namespace detail

[[nodiscard]] inline std::vector<Image> generate(Image base, std::uint32_t levels, Settings settings) {
  const std::uint32_t native = settings.native_size;
  if (native != 0 && (native & (native - 1)) == 0 && native < base.width && base.width == base.height &&
      (base.width & (base.width - 1)) == 0) {
    const std::uint32_t extra = static_cast<std::uint32_t>(std::countr_zero(base.width / native));
    const std::uint32_t native_levels = levels > extra ? levels - extra : 0;
    std::vector<Image> mips = detail::generate_native(base.resized(native), native_levels, settings);
    std::vector<Image> out;
    const std::uint32_t prefix = std::min(extra, levels + 1);
    out.reserve(prefix + (levels >= extra ? mips.size() : 0));
    for (std::uint32_t level = 0; level < prefix; ++level) {
      out.push_back(mips[0].resized(base.width >> level));
    }
    if (levels >= extra) {
      for (auto& mip : mips) out.push_back(std::move(mip));
    }
    return out;
  }
  return detail::generate_native(std::move(base), levels, settings);
}

}  // namespace facile::core::texture_mipmap
