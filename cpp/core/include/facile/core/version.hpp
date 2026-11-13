#pragma once

#include <string_view>

namespace facile::core {

// Protocol/game version target for the C++ rewrite bootstrap.
inline constexpr int kProtocolVersion = 777;
inline constexpr std::string_view kGameVersion = "26.3";
inline constexpr std::string_view kProjectName = "facile";

std::string_view version_string();

} // namespace facile::core
