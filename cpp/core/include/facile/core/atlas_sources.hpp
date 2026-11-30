#pragma once

// Port of deterministic atlas sprite source logic from
// crates/horizon-client-render/src/atlas_sources.rs:
// SpriteSourceList definitions, filter pattern, sprite listing, and generated
// sprite pixel operations (unstitch, paletted permutations).

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core::atlas_sources {

struct Region {
  std::string sprite;
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;

  [[nodiscard]] bool operator==(const Region& o) const = default;
};

struct DirectorySource {
  std::string source;
  std::string prefix;
};

struct SingleSource {
  std::string resource;
  std::optional<std::string> sprite;
};

struct FilterPattern {
  // A small regex subset for filter blocks (Java Pattern.asPredicate()
  // semantics: unanchored search). Supports literals, ., classes [a-z_]/[^..],
  // escapes, * + ? quantifiers, ^/$ and top-level alternation with |.
  struct Atom {
    enum class Kind : std::uint8_t { Any, Lit, Class, Start, End };
    Kind kind = Kind::Any;
    char32_t lit = 0;
    std::vector<std::pair<char32_t, char32_t>> ranges;
    bool negate = false;
  };
  struct Item {
    Atom atom;
    std::size_t min = 1;
    std::size_t max = 1;
  };
  std::vector<std::vector<Item>> alternatives;

  [[nodiscard]] static std::optional<FilterPattern> compile(std::string_view src) {
    FilterPattern out;
    out.alternatives.emplace_back();
    std::vector<char32_t> chars;
    chars.reserve(src.size());
    for (unsigned char c : src) chars.push_back(static_cast<char32_t>(c));
    std::size_t i = 0;
    while (i < chars.size()) {
      Atom atom;
      switch (chars[i]) {
        case U'|':
          out.alternatives.emplace_back();
          ++i;
          continue;
        case U'.':
          atom.kind = Atom::Kind::Any;
          break;
        case U'^':
          atom.kind = Atom::Kind::Start;
          break;
        case U'$':
          atom.kind = Atom::Kind::End;
          break;
        case U'\\':
          ++i;
          if (i >= chars.size()) return std::nullopt;
          if (chars[i] == U'd') {
            atom.kind = Atom::Kind::Class;
            atom.ranges.push_back({U'0', U'9'});
          } else if (chars[i] == U'w') {
            atom.kind = Atom::Kind::Class;
            atom.ranges.push_back({U'a', U'z'});
            atom.ranges.push_back({U'A', U'Z'});
            atom.ranges.push_back({U'0', U'9'});
            atom.ranges.push_back({U'_', U'_'});
          } else {
            atom.kind = Atom::Kind::Lit;
            atom.lit = chars[i];
          }
          break;
        case U'[': {
          ++i;
          if (i >= chars.size()) return std::nullopt;
          const bool negate = chars[i] == U'^';
          if (negate) ++i;
          atom.kind = Atom::Kind::Class;
          atom.negate = negate;
          while (true) {
            if (i >= chars.size()) return std::nullopt;
            char32_t c = chars[i];
            if (c == U']' && !atom.ranges.empty()) break;
            if (c == U'\\') {
              ++i;
              if (i >= chars.size()) return std::nullopt;
              c = chars[i];
            }
            if (i + 2 < chars.size() && chars[i + 1] == U'-' && chars[i + 2] != U']') {
              atom.ranges.push_back({c, chars[i + 2]});
              i += 3;
            } else {
              atom.ranges.push_back({c, c});
              ++i;
            }
          }
          break;
        }
        case U'(':
        case U')':
        case U'{':
        case U'}':
          return std::nullopt;
        default:
          atom.kind = Atom::Kind::Lit;
          atom.lit = chars[i];
          break;
      }
      ++i;
      std::size_t min = 1;
      std::size_t max = 1;
      if (i < chars.size()) {
        if (chars[i] == U'*') {
          min = 0;
          max = static_cast<std::size_t>(-1);
          ++i;
        } else if (chars[i] == U'+') {
          min = 1;
          max = static_cast<std::size_t>(-1);
          ++i;
        } else if (chars[i] == U'?') {
          min = 0;
          max = 1;
          ++i;
        }
      }
      out.alternatives.back().push_back(Item{std::move(atom), min, max});
    }
    return out;
  }

  [[nodiscard]] bool is_match(std::string_view text) const {
    std::vector<char32_t> chars;
    chars.reserve(text.size());
    for (unsigned char c : text) chars.push_back(static_cast<char32_t>(c));
    for (const auto& alt : alternatives) {
      for (std::size_t start = 0; start <= chars.size(); ++start) {
        if (run(alt, chars, start, 0)) return true;
      }
    }
    return false;
  }

 private:
  static bool one(const Atom& atom, char32_t c) {
    switch (atom.kind) {
      case Atom::Kind::Any:
        return c != U'\n';
      case Atom::Kind::Lit:
        return atom.lit == c;
      case Atom::Kind::Class: {
        bool in = false;
        for (const auto& [lo, hi] : atom.ranges) {
          if (lo <= c && c <= hi) {
            in = true;
            break;
          }
        }
        return in != atom.negate;
      }
      case Atom::Kind::Start:
      case Atom::Kind::End:
        return false;
    }
    return false;
  }

  static bool run(const std::vector<Item>& items, const std::vector<char32_t>& text, std::size_t at,
                  std::size_t item_index) {
    if (item_index >= items.size()) return true;
    const Item& item = items[item_index];
    if (item.atom.kind == Atom::Kind::Start) {
      return at == 0 && run(items, text, at, item_index + 1);
    }
    if (item.atom.kind == Atom::Kind::End) {
      return at == text.size() && run(items, text, at, item_index + 1);
    }
    std::size_t count = 0;
    while (count < item.max && at + count < text.size() && one(item.atom, text[at + count])) {
      ++count;
    }
    const std::size_t min = item.min;
    for (std::size_t n = count + 1; n-- > min;) {
      if (run(items, text, at + n, item_index + 1)) return true;
      if (n == min) break;
    }
    return false;
  }
};

struct FilterSource {
  std::optional<FilterPattern> namespace_pattern;
  std::optional<FilterPattern> path_pattern;
};

struct UnstitchSource {
  std::string resource;
  std::vector<Region> regions;
  double divisor_x = 1.0;
  double divisor_y = 1.0;
};

struct PalettedPermutationsSource {
  std::vector<std::string> textures;
  std::string palette_key;
  std::map<std::string, std::string> permutations;
  std::string separator = "_";
};

using SpriteSource = std::variant<DirectorySource, SingleSource, FilterSource, UnstitchSource, PalettedPermutationsSource>;

struct FileOrigin {
  std::string texture;
  [[nodiscard]] bool operator==(const FileOrigin&) const = default;
};
struct RegionOrigin {
  std::string texture;
  Region region;
  double divisor_x = 1.0;
  double divisor_y = 1.0;
  [[nodiscard]] bool operator==(const RegionOrigin& o) const = default;
};
struct PalettedOrigin {
  std::string texture;
  std::string palette_key;
  std::string palette;
  [[nodiscard]] bool operator==(const PalettedOrigin&) const = default;
};
using SpriteOrigin = std::variant<FileOrigin, RegionOrigin, PalettedOrigin>;

[[nodiscard]] inline std::string qualified(std::string_view id) {
  if (id.find(':') != std::string_view::npos) return std::string(id);
  return "minecraft:" + std::string(id);
}

[[nodiscard]] inline std::filesystem::path texture_path(const std::filesystem::path& root, std::string_view texture,
                                                        std::string_view directory) {
  static constexpr std::string_view kNowhere = "assets/minecraft/textures/horizon/refused.png";
  if (texture.rfind("horizon_cit:", 0) == 0) {
    // Custom Item Textures ids are outside normal textures; caller usually
    // resolves them separately. Keep the same "never there" fallback here.
    return root / std::filesystem::path(std::string(kNowhere));
  }
  const auto colon = texture.find(':');
  const std::string_view ns = colon == std::string_view::npos ? "minecraft" : texture.substr(0, colon);
  const std::string_view path = colon == std::string_view::npos ? texture : texture.substr(colon + 1);
  const std::string rel = "assets/" + std::string(ns) + "/" + std::string(directory) + "/" + std::string(path) + ".png";
  bool stays = true;
  std::size_t start = 0;
  while (start <= rel.size()) {
    const std::size_t slash = rel.find('/', start);
    const std::size_t len = slash == std::string::npos ? rel.size() - start : slash - start;
    const std::string_view seg(rel.data() + start, len);
    if (seg.empty() || seg == "." || seg == ".." || seg.find('\\') != std::string_view::npos) {
      stays = false;
      break;
    }
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return root / (stays ? rel : std::string(kNowhere.data(), kNowhere.size()));
}

[[nodiscard]] inline bool texture_exists(const std::vector<std::string>& textures, std::string_view name) {
  return std::binary_search(textures.begin(), textures.end(), std::string(name),
                            [](std::string_view a, std::string_view b) { return a < b; });
}

[[nodiscard]] inline std::map<std::string, SpriteOrigin> list(const std::vector<SpriteSource>& sources,
                                                              const std::vector<std::string>& textures) {
  std::map<std::string, SpriteOrigin> out;
  for (const auto& source : sources) {
    if (const auto* dir = std::get_if<DirectorySource>(&source)) {
      const std::string dir_prefix = dir->source + "/";
      for (const auto& t : textures) {
        const auto colon = t.find(':');
        const std::string_view ns = colon == std::string::npos ? "minecraft" : std::string_view(t).substr(0, colon);
        const std::string_view path = colon == std::string::npos ? std::string_view(t) : std::string_view(t).substr(colon + 1);
        if (path.rfind(dir_prefix, 0) == 0) {
          const std::string rest(path.substr(dir_prefix.size()));
          out[std::string(ns) + ":" + dir->prefix + rest] = FileOrigin{t};
        }
      }
    } else if (const auto* single = std::get_if<SingleSource>(&source)) {
      if (texture_exists(textures, single->resource)) {
        out[qualified(single->sprite.value_or(single->resource))] = FileOrigin{single->resource};
      }
    } else if (const auto* filter = std::get_if<FilterSource>(&source)) {
      for (auto it = out.begin(); it != out.end();) {
        const auto colon = it->first.find(':');
        const std::string_view ns =
            colon == std::string::npos ? "minecraft" : std::string_view(it->first).substr(0, colon);
        const std::string_view path =
            colon == std::string::npos ? std::string_view(it->first) : std::string_view(it->first).substr(colon + 1);
        const bool ns_match = !filter->namespace_pattern || filter->namespace_pattern->is_match(ns);
        const bool path_match = !filter->path_pattern || filter->path_pattern->is_match(path);
        if (ns_match && path_match) {
          it = out.erase(it);
        } else {
          ++it;
        }
      }
    } else if (const auto* unstitch = std::get_if<UnstitchSource>(&source)) {
      if (texture_exists(textures, unstitch->resource)) {
        for (const auto& region : unstitch->regions) {
          Region r = region;
          r.sprite = qualified(r.sprite);
          out[r.sprite] = RegionOrigin{unstitch->resource, r, unstitch->divisor_x, unstitch->divisor_y};
        }
      }
    } else if (const auto* pal = std::get_if<PalettedPermutationsSource>(&source)) {
      for (const auto& base : pal->textures) {
        if (!texture_exists(textures, base)) continue;
        for (const auto& [suffix, palette] : pal->permutations) {
          out[base + pal->separator + suffix] = PalettedOrigin{base, pal->palette_key, palette};
        }
      }
    }
  }
  return out;
}

struct Image {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::vector<std::uint8_t> rgba;

  [[nodiscard]] bool operator==(const Image&) const = default;
};

[[nodiscard]] inline std::vector<std::uint32_t> argb_from_rgba(const std::vector<std::uint8_t>& rgba) {
  std::vector<std::uint32_t> out(rgba.size() / 4);
  for (std::size_t i = 0; i < out.size(); ++i) {
    const std::size_t p = i * 4;
    out[i] = (static_cast<std::uint32_t>(rgba[p + 3]) << 24) | (static_cast<std::uint32_t>(rgba[p]) << 16) |
             (static_cast<std::uint32_t>(rgba[p + 1]) << 8) | static_cast<std::uint32_t>(rgba[p + 2]);
  }
  return out;
}

[[nodiscard]] inline bool apply_palette(std::vector<std::uint32_t>& pixels, const std::vector<std::uint32_t>& key,
                                        const std::vector<std::uint32_t>& target) {
  if (key.size() != target.size()) return false;
  std::map<std::uint32_t, std::uint32_t> map;
  for (std::size_t i = 0; i < key.size(); ++i) {
    const std::uint32_t k = key[i];
    if ((k >> 24) != 0) {
      map[k | 0xFF000000u] = target[i];
    }
  }
  for (auto& pixel : pixels) {
    const std::uint32_t alpha = pixel >> 24;
    if (alpha == 0) continue;
    const std::uint32_t rgb = pixel | 0xFF000000u;
    auto it = map.find(rgb);
    const std::uint32_t t = it == map.end() ? rgb : it->second;
    pixel = ((alpha * (t >> 24) / 255u) << 24) | (t & 0x00FFFFFFu);
  }
  return true;
}

using LoadFn = Image (*)(void* ctx, std::string_view texture, std::string_view directory);

[[nodiscard]] inline std::optional<Image> generate(const SpriteOrigin& origin, void* ctx, LoadFn load) {
  if (std::holds_alternative<FileOrigin>(origin)) return std::nullopt;
  if (const auto* reg = std::get_if<RegionOrigin>(&origin)) {
    const Image img = load(ctx, reg->texture, "textures");
    if (img.rgba.empty()) return std::nullopt;
    const double x_scale = static_cast<double>(img.width) / reg->divisor_x;
    const double y_scale = static_cast<double>(img.height) / reg->divisor_y;
    const auto x = static_cast<std::int64_t>(std::floor(reg->region.x * x_scale));
    const auto y = static_cast<std::int64_t>(std::floor(reg->region.y * y_scale));
    const auto width = static_cast<std::int64_t>(std::floor(reg->region.width * x_scale));
    const auto height = static_cast<std::int64_t>(std::floor(reg->region.height * y_scale));
    if (width <= 0 || height <= 0) return std::nullopt;
    Image out;
    out.width = static_cast<std::uint32_t>(width);
    out.height = static_cast<std::uint32_t>(height);
    out.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    for (std::int64_t row = 0; row < height; ++row) {
      for (std::int64_t col = 0; col < width; ++col) {
        const std::int64_t sx = x + col;
        const std::int64_t sy = y + row;
        if (sx < 0 || sy < 0 || sx >= static_cast<std::int64_t>(img.width) ||
            sy >= static_cast<std::int64_t>(img.height)) {
          continue;
        }
        const std::size_t s = (static_cast<std::size_t>(sy) * img.width + static_cast<std::size_t>(sx)) * 4;
        const std::size_t d = (static_cast<std::size_t>(row) * static_cast<std::size_t>(width) +
                               static_cast<std::size_t>(col)) *
                              4;
        std::copy_n(img.rgba.data() + s, 4, out.rgba.data() + d);
      }
    }
    return out;
  }
  if (const auto* pal = std::get_if<PalettedOrigin>(&origin)) {
    const Image img = load(ctx, pal->texture, "textures");
    const Image key_img = load(ctx, pal->palette_key, "textures/palettes");
    const Image target_img = load(ctx, pal->palette, "textures/palettes");
    if (img.rgba.empty() || key_img.rgba.empty() || target_img.rgba.empty()) return std::nullopt;
    auto mapped = argb_from_rgba(img.rgba);
    const auto key = argb_from_rgba(key_img.rgba);
    const auto target = argb_from_rgba(target_img.rgba);
    if (!apply_palette(mapped, key, target)) return std::nullopt;
    Image out;
    out.width = img.width;
    out.height = img.height;
    out.rgba.resize(mapped.size() * 4);
    for (std::size_t i = 0; i < mapped.size(); ++i) {
      const std::uint32_t p = mapped[i];
      const std::size_t o = i * 4;
      out.rgba[o] = static_cast<std::uint8_t>((p >> 16) & 0xFF);
      out.rgba[o + 1] = static_cast<std::uint8_t>((p >> 8) & 0xFF);
      out.rgba[o + 2] = static_cast<std::uint8_t>(p & 0xFF);
      out.rgba[o + 3] = static_cast<std::uint8_t>((p >> 24) & 0xFF);
    }
    return out;
  }
  return std::nullopt;
}

}  // namespace facile::core::atlas_sources
