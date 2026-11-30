#include "facile/core/java_string.hpp"

#include <iostream>

int main() {
  using facile::core::JavaString;
  // ASCII.
  auto s = JavaString::from_utf8("facile");
  if (s.to_utf8() != "facile") return 1;
  // Valid surrogate pair U+1F600.
  JavaString emoji(std::vector<std::uint16_t>{0xD83D, 0xDE00});
  if (emoji.to_utf8_lossy().size() != 4) { std::cerr << "emoji\n"; return 1; }
  // Unpaired surrogates replaced with '?'.
  JavaString bad(std::vector<std::uint16_t>{0xD800, 0x61, 0xDC00});
  auto fixed = bad.to_utf8_lossy();
  if (fixed.find('?') == std::string::npos) { std::cerr << "replacement\n"; return 1; }
  if (fixed.find('a') == std::string::npos) { std::cerr << "preserved\n"; return 1; }
  // UTF-8 -> UTF-16 decode.
  auto decoded = JavaString::from_utf8("a\xC3\xA9"); // a + é
  if (decoded.units.size() != 2 || decoded.units[1] != 0xE9) { std::cerr << "utf8->utf16\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
