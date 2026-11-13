#include "facile/core/version.hpp"

#include <iostream>
#include <string_view>

int main() {
  if (facile::core::kProtocolVersion != 777) {
    std::cerr << "unexpected protocol version\n";
    return 1;
  }
  if (facile::core::kGameVersion != std::string_view("26.3")) {
    std::cerr << "unexpected game version\n";
    return 1;
  }
  if (facile::core::version_string().empty()) {
    std::cerr << "empty version string\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
