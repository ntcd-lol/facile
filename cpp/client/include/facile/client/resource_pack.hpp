#pragma once

#include "facile/core/json.hpp"
#include "facile/core/text_component.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace facile::client::resource_pack {

using Json = facile::core::json::Value;

// --- Pack format compatibility (ported from packs.rs) ---

inline constexpr std::pair<std::int64_t, std::int64_t> kResourceFormat{97, 1};
inline constexpr std::pair<std::int64_t, std::int64_t> kDataPackFormat{97, 0};

enum class Compat { Compatible, TooOld, TooNew, Unknown };

using Format = std::pair<std::int64_t, std::int64_t>;

inline std::int64_t last_pre_minor(Format current) {
  if (current.first == kDataPackFormat.first) return 81;
  return 64;
}

inline std::optional<Format> format_of(const Json& v) {
  if (v.is_number()) {
    auto n = v.as_i64();
    if (!n) return std::nullopt;
    return Format{*n, 0};
  }
  if (auto* a = v.as_array()) {
    if (a->empty()) return std::nullopt;
    auto major = (*a)[0].as_i64();
    if (!major) return std::nullopt;
    std::int64_t minor = 0;
    if (a->size() > 1) {
      if (auto m = (*a)[1].as_i64()) minor = *m;
    }
    return Format{*major, minor};
  }
  return std::nullopt;
}

inline std::optional<Format> format_codec(const Json& v, std::int64_t default_minor) {
  auto non_negative = [](const Json& x) -> std::optional<std::int64_t> {
    std::optional<std::int64_t> n = x.as_i64();
    if (!n) {
      if (auto f = x.as_f64()) {
        double d = *f;
        if (std::isfinite(d)) n = static_cast<std::int64_t>(std::trunc(d));
      }
    }
    if (!n) return std::nullopt;
    if (*n < 0 || *n > static_cast<std::int64_t>(INT32_MAX)) return std::nullopt;
    return n;
  };
  if (auto* a = v.as_array()) {
    if (a->size() < 1 || a->size() > 256) return std::nullopt;
    std::vector<std::int64_t> list;
    list.reserve(a->size());
    for (const auto& e : *a) {
      auto n = non_negative(e);
      if (!n) return std::nullopt;
      list.push_back(*n);
    }
    std::int64_t minor = list.size() > 1 ? list[1] : default_minor;
    return Format{list[0], minor};
  }
  auto n = non_negative(v);
  if (!n) return std::nullopt;
  return Format{*n, default_minor};
}

inline std::optional<std::pair<std::int64_t, std::int64_t>> int_range_codec(const Json& v) {
  auto as_int = [](const Json& x) -> std::optional<std::int64_t> {
    auto n = x.as_i64();
    if (!n) return std::nullopt;
    if (*n < static_cast<std::int64_t>(INT32_MIN) || *n > static_cast<std::int64_t>(INT32_MAX)) return std::nullopt;
    return n;
  };
  if (auto* a = v.as_array()) {
    if (a->size() != 2) return std::nullopt;
    auto min = as_int((*a)[0]);
    auto max = as_int((*a)[1]);
    if (!min || !max) return std::nullopt;
    if (*min > *max) return std::nullopt;
    return std::pair{*min, *max};
  }
  if (v.is_object()) {
    auto min = as_int(v["min_inclusive"]);
    auto max = as_int(v["max_inclusive"]);
    if (!min || !max) return std::nullopt;
    if (*min > *max) return std::nullopt;
    return std::pair{*min, *max};
  }
  return std::nullopt;
}

template <typename T, typename Parse>
inline std::optional<std::optional<T>> optional_field(const Json& v, Parse parse) {
  if (v.is_null()) return std::optional<T>{std::nullopt};
  auto r = parse(v);
  if (!r) return std::nullopt; // parse error
  return std::optional<T>{*r};
}

inline std::optional<std::string> validate_pack_format_for_range(std::int64_t main_format, std::int64_t min,
                                                                 std::int64_t max) {
  if (main_format < min || main_format > max) {
    return "Pack declared support for versions " + std::to_string(min) + " to " + std::to_string(max) +
           " but declared main format is " + std::to_string(main_format);
  }
  if (main_format < 15) {
    return std::string(
        "Multi-version packs cannot support minimum version of less than 15, since this will leave versions in range unable to load pack.");
  }
  return std::nullopt;
}

inline std::string format_text(Format f) {
  if (f.second == static_cast<std::int64_t>(INT32_MAX)) return std::to_string(f.first) + ".*";
  return std::to_string(f.first) + "." + std::to_string(f.second);
}

struct PackRangeResult {
  Format min;
  Format max;
  std::string error;
  bool ok = false;
};

inline PackRangeResult validate_new_format(Format min, Format max, std::optional<std::int64_t> format,
                                           std::optional<std::pair<std::int64_t, std::int64_t>> supported,
                                           std::int64_t lpm) {
  const char* OLD = "supported_formats";
  std::int64_t major_min = min.first, major_max = max.first;
  if (min > max) {
    return {{}, {}, "Pack min_format (" + format_text(min) + ") is greater than max_format (" + format_text(max) + ")", false};
  }
  if (major_min > lpm) {
    if (supported) {
      return {{}, {},
              std::string("Pack key ") + OLD + " is deprecated starting from pack format " + std::to_string(lpm + 1) +
                  ". Remove " + OLD + " from your pack.mcmeta.",
              false};
    }
    if (format) {
      if (auto err = validate_pack_format_for_range(*format, major_min, major_max)) return {{}, {}, *err, false};
    }
  } else {
    if (!supported) {
      return {{}, {},
              "Pack declares support for format " + std::to_string(major_min) +
                  ", but game versions supporting formats 15 to " + std::to_string(lpm) + " require a " + OLD +
                  " field. Add \"" + OLD + "\": [" + std::to_string(major_min) + ", " + std::to_string(lpm) +
                  "] or require a version greater or equal to " + std::to_string(lpm + 1) + ".0.",
              false};
    }
    if (supported->first != major_min) {
      return {{}, {},
              "Pack version declaration mismatch between " + std::string(OLD) + " (from " +
                  std::to_string(supported->first) + ") and min_format (" + format_text(min) + ")",
              false};
    }
    if (supported->second != major_max && supported->second != lpm) {
      return {{}, {},
              "Pack version declaration mismatch between " + std::string(OLD) + " (up to " +
                  std::to_string(supported->second) + ") and max_format (" + format_text(max) + ")",
              false};
    }
    if (!format) {
      return {{}, {},
              "Pack declares support for formats up to " + std::to_string(lpm) +
                  ", but game versions supporting formats 15 to " + std::to_string(lpm) +
                  " require a pack_format field. Add \"pack_format\": " + std::to_string(major_min) +
                  " or require a version greater or equal to " + std::to_string(lpm + 1) + ".0.",
              false};
    }
    if (auto err = validate_pack_format_for_range(*format, major_min, major_max)) return {{}, {}, *err, false};
  }
  return {min, max, {}, true};
}

inline PackRangeResult validate_old_format(std::pair<std::int64_t, std::int64_t> supported,
                                           std::optional<std::int64_t> format, std::int64_t lpm) {
  auto [min, max] = supported;
  if (max > lpm) {
    return {{}, {},
            "Pack declares support for version newer than " + std::to_string(lpm) +
                ", but is missing mandatory fields min_format and max_format",
            false};
  }
  if (!format) {
    return {{}, {},
            "Pack declares support for formats up to " + std::to_string(lpm) +
                ", but game versions supporting formats 15 to " + std::to_string(lpm) +
                " require a pack_format field. Add \"pack_format\": " + std::to_string(min) +
                " or require a version greater or equal to " + std::to_string(lpm + 1) + ".0.",
            false};
  }
  if (auto err = validate_pack_format_for_range(*format, min, max)) return {{}, {}, *err, false};
  return {{min, 0}, {max, 0}, {}, true};
}

inline PackRangeResult validate_pack_range(const Json& pack, std::int64_t lpm) {
  const char* CONTEXT = "Pack";
  const char* OLD = "supported_formats";
  auto bad = [&](const char* field) { return PackRangeResult{{}, {}, std::string(CONTEXT) + " field " + field + " does not parse", false}; };

  auto min_opt = optional_field<Format>(pack["min_format"], [](const Json& v) { return format_codec(v, 0); });
  if (!min_opt) return bad("min_format");
  auto max_opt = optional_field<Format>(pack["max_format"], [](const Json& v) { return format_codec(v, static_cast<std::int64_t>(INT32_MAX)); });
  if (!max_opt) return bad("max_format");
  auto format_opt = optional_field<std::int64_t>(pack["pack_format"], [](const Json& v) -> std::optional<std::int64_t> {
    auto n = v.as_i64();
    if (!n) return std::nullopt;
    if (*n < static_cast<std::int64_t>(INT32_MIN) || *n > static_cast<std::int64_t>(INT32_MAX)) return std::nullopt;
    return n;
  });
  if (!format_opt) return bad("pack_format");
  auto supported_opt = optional_field<std::pair<std::int64_t, std::int64_t>>(pack[OLD], int_range_codec);
  if (!supported_opt) return bad(OLD);

  bool has_min = min_opt->has_value();
  bool has_max = max_opt->has_value();
  if (has_min != has_max) {
    return {{}, {}, std::string(CONTEXT) + " missing field, must declare both min_format and max_format", false};
  }
  if (has_min && has_max) {
    return validate_new_format(**min_opt, **max_opt, *format_opt, *supported_opt, lpm);
  }
  if (supported_opt->has_value()) {
    return validate_old_format(**supported_opt, *format_opt, lpm);
  }
  if (format_opt->has_value()) {
    std::int64_t main = **format_opt;
    if (main > lpm) {
      return {{}, {},
              std::string(CONTEXT) + " declares support for version newer than " + std::to_string(lpm) +
                  ", but is missing mandatory fields min_format and max_format",
              false};
    }
    return {{main, 0}, {main, 0}, {}, true};
  }
  return {{}, {}, std::string(CONTEXT) + " could not be parsed, missing format version information", false};
}

inline Compat compatibility_for(const Json& meta, Format current) {
  auto r = validate_pack_range(meta["pack"], last_pre_minor(current));
  if (!r.ok) return Compat::Unknown;
  if (r.max < current) return Compat::TooOld;
  if (current < r.min) return Compat::TooNew;
  return Compat::Compatible;
}

inline Compat compatibility(const Json& meta) { return compatibility_for(meta, kResourceFormat); }
inline bool compatible(const Json& meta) { return compatibility(meta) == Compat::Compatible; }

// --- Text component parsing from pack.mcmeta JSON (ported from packs.rs) ---

inline facile::core::TextStyle style_of(const facile::core::json::Object& o) {
  facile::core::TextStyle s;
  auto itc = o.find("color");
  if (itc != o.end() && itc->second.is_string()) {
    const std::string& c = *itc->second.as_string();
    if (auto named = facile::core::named_color(c)) s.color = *named;
    else if (c.size() > 1 && c[0] == '#') {
      try {
        std::uint32_t rgb = static_cast<std::uint32_t>(std::stoul(c.substr(1), nullptr, 16));
        s.color = rgb;
      } catch (...) {}
    }
  }
  auto flag = [&](const char* k) -> std::optional<bool> {
    auto it = o.find(k);
    if (it == o.end()) return std::nullopt;
    return it->second.as_bool();
  };
  s.bold = flag("bold");
  s.italic = flag("italic");
  s.underlined = flag("underlined");
  s.strikethrough = flag("strikethrough");
  s.obfuscated = flag("obfuscated");
  return s;
}

inline facile::core::TextComponent component(const Json& v);

inline facile::core::TextStyle build_component(const Json& v, const facile::core::TextStyle& parent,
                                               facile::core::TextComponent& out) {
  if (auto* a = v.as_array()) {
    if (a->empty()) return {};
    facile::core::TextStyle own = build_component((*a)[0], parent, out);
    facile::core::TextStyle style = own;
    style.inherit(parent);
    for (std::size_t i = 1; i < a->size(); ++i) build_component((*a)[i], style, out);
    return own;
  }
  if (auto* o = v.as_object()) {
    facile::core::TextStyle own = style_of(*o);
    facile::core::TextStyle style = own;
    style.inherit(parent);
    auto itText = o->find("text");
    if (itText != o->end() && itText->second.is_string()) {
      facile::core::TextComponent t = facile::core::TextComponent::literal(*itText->second.as_string());
      t.with_style(style);
      out.append(std::move(t));
    } else {
      auto itTr = o->find("translate");
      if (itTr != o->end() && itTr->second.is_string()) {
        std::vector<facile::core::TextComponent> args;
        auto itWith = o->find("with");
        if (itWith != o->end() && itWith->second.is_array()) {
          for (const auto& e : *itWith->second.as_array()) args.push_back(component(e));
        }
        facile::core::TextComponent t = facile::core::TextComponent::translatable(*itTr->second.as_string(), std::move(args));
        t.with_style(style);
        out.append(std::move(t));
      }
    }
    auto itExtra = o->find("extra");
    if (itExtra != o->end()) {
      if (itExtra->second.is_array()) {
        for (const auto& e : *itExtra->second.as_array()) build_component(e, style, out);
      } else if (!itExtra->second.is_null()) {
        build_component(itExtra->second, style, out);
      }
    }
    return own;
  }
  if (v.is_string()) {
    facile::core::TextComponent t = facile::core::TextComponent::literal(*v.as_string());
    t.with_style(parent);
    out.append(std::move(t));
    return {};
  }
  if (v.is_number()) {
    auto f = v.as_f64();
    std::string s;
    if (f) {
      auto i = v.as_i64();
      if (i && static_cast<double>(*i) == *f) s = std::to_string(*i);
      else {
        std::ostringstream oss;
        oss << *f;
        s = oss.str();
      }
    }
    facile::core::TextComponent t = facile::core::TextComponent::literal(s);
    t.with_style(parent);
    out.append(std::move(t));
    return {};
  }
  if (v.is_bool()) {
    bool b = *v.as_bool();
    facile::core::TextComponent t = facile::core::TextComponent::literal(b ? "true" : "false");
    t.with_style(parent);
    out.append(std::move(t));
    return {};
  }
  return {};
}

inline std::pair<facile::core::TextComponent, facile::core::TextStyle> component_root(const Json& v) {
  facile::core::TextComponent out = facile::core::TextComponent::literal("");
  facile::core::TextStyle root = build_component(v, {}, out);
  return {std::move(out), root};
}

inline facile::core::TextComponent component(const Json& v) { return component_root(v).first; }

// --- JSON/metadata helpers ---

inline std::optional<Json> first_json(std::string_view bytes) {
  if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
      static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF) {
    bytes.remove_prefix(3);
  }
  try {
    return facile::core::json::parse_first(bytes);
  } catch (...) {
    return std::nullopt;
  }
}

inline std::optional<Json> parse_meta(std::string_view bytes) { return first_json(bytes); }

// --- Overlay/filter/path helpers ---

inline bool stays_inside(std::string_view name) {
  if (name.find(':') != std::string_view::npos) return false;
  if (name.find('\0') != std::string_view::npos) return false;
  std::size_t start = 0;
  while (start <= name.size()) {
    std::size_t end = name.find('/', start);
    if (end == std::string_view::npos) end = name.size();
    std::string_view part = name.substr(start, end - start);
    if (part.empty() || part == "." || part == "..") return false;
    if (end == name.size()) break;
    start = end + 1;
  }
  return true;
}

struct Filter {
  std::optional<std::string> namespace_pattern;
  std::optional<std::string> path_pattern;

  [[nodiscard]] bool blocks(std::string_view file) const {
    constexpr std::string_view prefix = "assets/";
    if (file.size() < prefix.size() || file.substr(0, prefix.size()) != prefix) return false;
    std::string_view rest = file.substr(prefix.size());
    auto slash = rest.find('/');
    if (slash == std::string_view::npos) return false;
    std::string_view ns = rest.substr(0, slash);
    std::string_view p = rest.substr(slash + 1);
    auto match = [](const std::optional<std::string>& pat, std::string_view s) {
      if (!pat) return true;
      try {
        std::regex re(*pat, std::regex::ECMAScript);
        return std::regex_match(std::string(s), re);
      } catch (...) { return false; }
    };
    return match(namespace_pattern, ns) && match(path_pattern, p);
  }
};

inline std::vector<Filter> filter_of(const Json& meta) {
  std::vector<Filter> out;
  auto* arr = meta["filter"]["block"].as_array();
  if (!arr) return out;
  for (const auto& b : *arr) {
    Filter f;
    auto* o = b.as_object();
    if (o) {
      auto ns = o->find("namespace");
      if (ns != o->end() && ns->second.is_string()) f.namespace_pattern = *ns->second.as_string();
      auto pa = o->find("path");
      if (pa != o->end() && pa->second.is_string()) f.path_pattern = *pa->second.as_string();
    }
    out.push_back(std::move(f));
  }
  return out;
}

inline bool overlay_applies(const Json& entry, Format current = kResourceFormat) {
  auto minF = format_of(entry["min_format"]);
  auto maxF = format_of(entry["max_format"]);
  if (minF && maxF) {
    Format maxAdj = {maxF->first, maxF->second == 0 ? INT64_MAX : maxF->second};
    return *minF <= current && current <= maxAdj;
  }
  const Json& formats = entry["formats"];
  if (auto n = formats.as_i64()) return *n == current.first;
  if (auto* a = formats.as_array()) {
    if (a->size() >= 2) {
      auto lo = (*a)[0].as_i64();
      auto hi = (*a)[1].as_i64();
      if (lo && hi) return *lo <= current.first && current.first <= *hi;
    }
    return false;
  }
  auto lo = formats["min_inclusive"].as_i64();
  auto hi = formats["max_inclusive"].as_i64();
  if (lo && hi) return *lo <= current.first && current.first <= *hi;
  return false;
}

inline std::vector<std::string> overlays_of(const Json& meta) {
  std::vector<std::string> out;
  auto* entries = meta["overlays"]["entries"].as_array();
  if (!entries) return out;
  for (const auto& e : *entries) {
    if (!overlay_applies(e)) continue;
    auto dir = e["directory"].as_string();
    if (!dir) continue;
    const std::string& d = *dir;
    bool ok = stays_inside(d) && d.find('/') == std::string::npos;
    if (ok) {
      for (unsigned char ch : d) {
        bool allowed = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                       (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.';
        if (!allowed) { ok = false; break; }
      }
    }
    if (ok) out.push_back(d);
  }
  return out;
}

// --- Merge ---

enum class MergeKind { Lang, Sounds, Font, Atlas, BlockStates };
inline constexpr std::string_view kBlockstateLayers = "horizon:layers";

inline std::optional<MergeKind> merge_kind(std::string_view name) {
  constexpr std::string_view prefix = "assets/";
  if (name.size() < prefix.size() || name.substr(0, prefix.size()) != prefix) return std::nullopt;
  std::string_view rest = name.substr(prefix.size());
  auto slash = rest.find('/');
  if (slash == std::string_view::npos) return std::nullopt;
  rest = rest.substr(slash + 1);
  if (rest == "sounds.json") return MergeKind::Sounds;
  constexpr std::string_view suffix = ".json";
  if (rest.size() < suffix.size() || rest.substr(rest.size() - suffix.size()) != suffix) return std::nullopt;
  std::string_view noExt = rest.substr(0, rest.size() - suffix.size());
  auto slash2 = noExt.find('/');
  if (slash2 == std::string_view::npos) return std::nullopt;
  std::string_view dir = noExt.substr(0, slash2);
  if (dir == "lang") return MergeKind::Lang;
  if (dir == "font") return MergeKind::Font;
  if (dir == "atlases") return MergeKind::Atlas;
  if (dir == "blockstates") return MergeKind::BlockStates;
  return std::nullopt;
}

inline std::optional<Json> merge(MergeKind kind, const std::vector<Json>& layers) {
  using Object = facile::core::json::Object;
  using Array = facile::core::json::Array;
  std::vector<Object> parsed;
  for (const auto& l : layers) {
    if (l.is_object()) parsed.push_back(*l.as_object());
  }
  if (kind == MergeKind::Lang) {
    Object out;
    for (auto& obj : parsed) for (auto& [k, v] : obj) out[k] = std::move(v);
    return Json(std::move(out));
  }
  if (kind == MergeKind::Sounds) {
    Object events;
    for (auto& obj : parsed) {
      for (auto& [event, def] : obj) {
        bool replace = false;
        if (def.is_object()) {
          auto it = def.as_object()->find("replace");
          if (it != def.as_object()->end() && it->second.is_bool()) replace = *it->second.as_bool();
        }
        if (events.find(event) == events.end() || replace) {
          Object fresh;
          if (def.is_object()) {
            auto it = def.as_object()->find("subtitle");
            if (it != def.as_object()->end()) fresh["subtitle"] = it->second;
          }
          fresh["sounds"] = Json(Array{});
          events[event] = Json(std::move(fresh));
        }
        if (events[event].is_object() && def.is_object()) {
          auto* evObj = events[event].as_object();
          auto itSounds = evObj->find("sounds");
          auto itMore = def.as_object()->find("sounds");
          if (itSounds != evObj->end() && itSounds->second.is_array() && itMore != def.as_object()->end() && itMore->second.is_array()) {
            auto* soundsArr = itSounds->second.as_array();
            for (const auto& sv : *itMore->second.as_array()) soundsArr->push_back(sv);
          }
        }
      }
    }
    return Json(std::move(events));
  }
  if (kind == MergeKind::Font) {
    Array items;
    for (auto it = parsed.rbegin(); it != parsed.rend(); ++it) {
      auto p = it->find("providers");
      if (p != it->end() && p->second.is_array()) {
        for (const auto& e : *p->second.as_array()) items.push_back(e);
      }
    }
    Object out;
    out["providers"] = Json(std::move(items));
    return Json(std::move(out));
  }
  if (kind == MergeKind::Atlas) {
    Array items;
    for (auto& obj : parsed) {
      auto p = obj.find("sources");
      if (p != obj.end() && p->second.is_array()) {
        for (const auto& e : *p->second.as_array()) items.push_back(e);
      }
    }
    Object out;
    out["sources"] = Json(std::move(items));
    return Json(std::move(out));
  }
  if (kind == MergeKind::BlockStates) {
    if (parsed.size() < 2) {
      if (parsed.empty()) return std::nullopt;
      return Json(std::move(parsed.back()));
    }
    Array arr;
    for (auto& obj : parsed) arr.push_back(Json(std::move(obj)));
    Object out;
    out[std::string(kBlockstateLayers)] = Json(std::move(arr));
    return Json(std::move(out));
  }
  return std::nullopt;
}

// --- Selection model ---

enum class Position { Top, Bottom };

struct Selectable {
  std::string id;
  bool required = false;
  Position position = Position::Top;
  bool fixed = false;
  bool compatible = true;

  bool operator==(const Selectable&) const = default;

  static Selectable optional_pack(std::string id, bool compatible) {
    return {std::move(id), false, Position::Top, false, compatible};
  }
  static Selectable vanilla() { return {"vanilla", true, Position::Bottom, false, true}; }
  static Selectable downloaded(std::string id, bool compatible) {
    return {std::move(id), true, Position::Top, true, compatible};
  }
};

inline bool is_downloaded_pack_id(std::string_view id) {
  return id.size() >= 7 && id.substr(0, 7) == "server/";
}

inline std::vector<std::string> player_pack_ids(const std::vector<std::string>& ids) {
  std::vector<std::string> out;
  for (const auto& id : ids) if (!is_downloaded_pack_id(id)) out.push_back(id);
  return out;
}

inline void insert_selectable(std::vector<Selectable>& list, Selectable pack, bool reverse) {
  Position own = pack.position;
  Position side;
  if ((own == Position::Top && !reverse) || (own == Position::Bottom && reverse)) side = Position::Top;
  else side = Position::Bottom;
  auto pinned = [&](const Selectable& p) { return p.fixed && p.position == own; };
  if (side == Position::Bottom) {
    std::size_t i = 0;
    while (i < list.size() && pinned(list[i])) ++i;
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(i), std::move(pack));
  } else {
    std::size_t i = list.size();
    while (i > 0 && pinned(list[i - 1])) --i;
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(i), std::move(pack));
  }
}

struct SelectionModel {
  std::vector<Selectable> available;
  std::vector<Selectable> unselected;
  std::vector<Selectable> selected;

  [[nodiscard]] std::vector<Selectable> rebuild(const std::vector<std::string>& ids) const {
    std::vector<Selectable> out;
    for (const auto& id : ids) {
      for (const auto& p : available) {
        if (p.id == id) { out.push_back(p); break; }
      }
    }
    for (const auto& p : available) {
      if (p.required) {
        bool has = false;
        for (const auto& o : out) if (o.id == p.id) { has = true; break; }
        if (!has) insert_selectable(out, p, false);
      }
    }
    return out;
  }

  static SelectionModel create(std::vector<Selectable> available, const std::vector<std::string>& selected_ids) {
    std::sort(available.begin(), available.end(), [](const Selectable& a, const Selectable& b) { return a.id < b.id; });
    available.erase(std::unique(available.begin(), available.end(), [](const Selectable& a, const Selectable& b) { return a.id == b.id; }), available.end());
    SelectionModel m;
    m.available = std::move(available);
    auto chosen = m.rebuild(selected_ids);
    std::reverse(chosen.begin(), chosen.end());
    for (const auto& p : m.available) {
      bool inChosen = false;
      for (const auto& c : chosen) if (c.id == p.id) { inChosen = true; break; }
      if (!inChosen) m.unselected.push_back(p);
    }
    m.selected = std::move(chosen);
    return m;
  }

  [[nodiscard]] const std::vector<Selectable>& list(bool isSelected) const { return isSelected ? selected : unselected; }
  [[nodiscard]] bool can_select(bool isSelected, std::size_t) const { return !isSelected; }
  [[nodiscard]] bool can_unselect(bool isSelected, std::size_t i) const { return isSelected && !selected[i].required; }
  [[nodiscard]] bool can_move_up(bool isSelected, std::size_t i) const {
    if (i == 0) return false;
    return !list(isSelected)[i - 1].fixed;
  }
  [[nodiscard]] bool can_move_down(bool isSelected, std::size_t i) const {
    const auto& l = list(isSelected);
    return i + 1 < l.size() && !l[i + 1].fixed;
  }
  void toggle(bool isSelected, std::size_t i) {
    auto& from = isSelected ? selected : unselected;
    auto& to = isSelected ? unselected : selected;
    Selectable p = std::move(from[i]);
    from.erase(from.begin() + static_cast<std::ptrdiff_t>(i));
    insert_selectable(to, std::move(p), true);
  }
  bool activate(bool isSelected, std::size_t i, bool confirmed) {
    if (can_select(isSelected, i)) {
      if (unselected[i].compatible || confirmed) { toggle(false, i); return true; }
      return false;
    }
    if (can_unselect(isSelected, i)) { toggle(true, i); return true; }
    return false;
  }
  bool move_by(bool isSelected, std::size_t i, bool up) {
    bool ok = up ? can_move_up(isSelected, i) : can_move_down(isSelected, i);
    if (!ok) return false;
    auto& l = isSelected ? selected : unselected;
    Selectable p = std::move(l[i]);
    l.erase(l.begin() + static_cast<std::ptrdiff_t>(i));
    l.insert(l.begin() + static_cast<std::ptrdiff_t>(up ? i - 1 : i + 1), std::move(p));
    return true;
  }
  [[nodiscard]] std::vector<std::string> commit() const {
    std::vector<std::string> ids;
    for (auto it = selected.rbegin(); it != selected.rend(); ++it) ids.push_back(it->id);
    auto rebuilt = rebuild(ids);
    std::vector<std::string> rebuiltIds;
    rebuiltIds.reserve(rebuilt.size());
    for (auto& p : rebuilt) rebuiltIds.push_back(std::move(p.id));
    return player_pack_ids(rebuiltIds);
  }
};

inline std::vector<Selectable> enabled_selectables(const std::vector<Selectable>& all,
                                                   const std::vector<std::string>& ids) {
  std::vector<Selectable> out;
  for (const auto& id : ids) {
    if (id == "vanilla") continue;
    for (const auto& p : all) if (p.id == id) { out.push_back(p); break; }
  }
  return out;
}

inline bool able_to_clear_any_pack(const std::vector<Selectable>& all, const std::vector<std::string>& selected) {
  return !enabled_selectables(all, selected).empty();
}

inline std::uint64_t unpack_budget(std::uint64_t total_zip_bytes) {
  std::uint64_t v = total_zip_bytes * 16u;
  if (v < (64ull << 20)) v = 64ull << 20;
  if (v > (8ull << 30)) v = 8ull << 30;
  return v;
}

} // namespace facile::client::resource_pack
