#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace facile::core {

// Java UTF-16 string (lossless unpaired-surrogate support), ported from horizon-world nbt::JavaString.
struct JavaString {
  std::vector<std::uint16_t> units;

  JavaString() = default;
  explicit JavaString(std::vector<std::uint16_t> u) : units(std::move(u)) {}

  // Build from UTF-8 (best-effort; prefer explicit units for lossless Java strings).
  [[nodiscard]] static JavaString from_utf8(std::string_view s) {
    JavaString out;
    for (unsigned char c : s) out.units.push_back(c); // bootstrap ASCII/UTF-8 pass-through; full UTF-8->UTF-16 TODO
    return out;
  }

  // Java String constructor from UTF-8 replaces malformed input; this bootstrap keeps bytes for ASCII.
  [[nodiscard]] static JavaString from_utf8_lossy(std::string_view s) { return from_utf8(s); }

  // UTF-16 -> UTF-8 with Java's replacement for unpaired surrogates ( '?' ) for robustness.
  [[nodiscard]] std::string to_utf8() const { return to_utf8_lossy(); }
  [[nodiscard]] std::string to_utf8_lossy() const {
    std::string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
      std::uint32_t cp = units[i];
      if (cp >= 0xD800 && cp <= 0xDBFF) {
        if (i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
          cp = 0x10000 + ((cp - 0xD800) << 10) + (units[++i] - 0xDC00);
        } else cp = '?';
      } else if (cp >= 0xDC00 && cp <= 0xDFFF) cp = '?';
      if (cp < 0x80) out.push_back(static_cast<char>(cp));
      else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
      else if (cp < 0x10000) { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
      else { out.push_back(static_cast<char>(0xF0 | (cp >> 18))); out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    }
    return out;
  }

  friend bool operator==(const JavaString&, const JavaString&) = default;
};

} // namespace facile::core
