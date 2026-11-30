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

  // Build from UTF-8, decoding to UTF-16 code units. Malformed sequences are replaced with U+FFFD.
  [[nodiscard]] static JavaString from_utf8(std::string_view s) {
    JavaString out;
    std::size_t i = 0;
    auto emit = [&](std::uint32_t cp) {
      if (cp < 0x10000) out.units.push_back(static_cast<std::uint16_t>(cp));
      else { cp -= 0x10000; out.units.push_back(static_cast<std::uint16_t>(0xD800 + (cp >> 10))); out.units.push_back(static_cast<std::uint16_t>(0xDC00 + (cp & 0x3FF))); }
    };
    while (i < s.size()) {
      unsigned char c = static_cast<unsigned char>(s[i]);
      if (c < 0x80) { emit(c); ++i; continue; }
      std::uint32_t cp; std::size_t need;
      if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; need = 1; }
      else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; need = 2; }
      else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; need = 3; }
      else { emit(0xFFFD); ++i; continue; }
      bool ok = true;
      for (std::size_t k = 1; k <= need; ++k) {
        if (i + k >= s.size() || (static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) { ok = false; break; }
        cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
      }
      // reject overlong / out-of-range / surrogates
      if (!ok || (need == 1 && cp < 0x80) || (need == 2 && cp < 0x800) || (need == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        emit(0xFFFD); ++i; continue;
      }
      emit(cp); i += need + 1;
    }
    return out;
  }

  // Java String constructor from UTF-8 replaces malformed input; same as from_utf8 here.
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
