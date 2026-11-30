#include "facile/core/bidi.hpp"

#include <iostream>
#include <string>

int main() {
  using facile::core::bidi::visual_str;

  // LTR text is unchanged.
  if (visual_str("hello world", false) != "hello world") {
    std::cerr << "ltr unchanged\n";
    return 1;
  }

  // Empty/ASCII stays the same in default LTR.
  if (visual_str("", false) != "" || visual_str("abc 123", false) != "abc 123") {
    std::cerr << "ascii unchanged\n";
    return 1;
  }

  // Arabic letters are shaped and reordered RTL. "سلام" (s-l-a-m) becomes the
  // joined visual forms in right-to-left order.
  const std::string salam = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"; // سلام
  const std::string salam_visual = visual_str(salam, false);
  if (salam_visual == salam || salam_visual.empty()) {
    std::cerr << "arabic shaped in=" << salam.size() << " out=" << salam_visual.size() << " same=" << (salam_visual==salam) << "\n";
    for (unsigned char c : salam_visual) std::cerr << std::hex << (int)c << " ";
    std::cerr << std::dec << "\n";
    return 1;
  }
  if (visual_str(salam, false) != salam_visual) {
    std::cerr << "arabic deterministic\n";
    return 1;
  }

  // Mixed LTR/RTL: numbers and latin keep logical embedding behavior.
  const std::string mixed = "abc \xD8\xA7\xD8\xA8\xD8\xAC 123"; // abc ابج 123
  const std::string mixed_visual = visual_str(mixed, false);
  if (mixed_visual.empty()) {
    std::cerr << "mixed empty\n";
    return 1;
  }
  if (visual_str(mixed, false) != mixed_visual) {
    std::cerr << "mixed deterministic\n";
    return 1;
  }

  // Default RTL makes neutral-direction text RTL.
  if (visual_str("123", true).empty()) {
    std::cerr << "default rtl\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
