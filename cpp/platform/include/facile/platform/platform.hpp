#pragma once

#include <cstddef>
#include <string_view>

namespace facile::platform {

enum class Os { Windows, Linux, MacOS, Unknown };

[[nodiscard]] constexpr Os current_os() {
#if defined(_WIN32)
  return Os::Windows;
#elif defined(__APPLE__)
  return Os::MacOS;
#elif defined(__linux__)
  return Os::Linux;
#else
  return Os::Unknown;
#endif
}

[[nodiscard]] inline std::string_view os_name(Os os) {
  switch (os) {
  case Os::Windows: return "windows";
  case Os::Linux: return "linux";
  case Os::MacOS: return "macos";
  default: return "unknown";
  }
}

[[nodiscard]] std::size_t hardware_concurrency();

} // namespace facile::platform
