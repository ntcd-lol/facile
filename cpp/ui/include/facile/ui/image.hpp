#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace facile::ui {

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;  // tightly packed RGBA8, top-to-bottom rows
};

bool load_png(const std::filesystem::path& path, Image& out, std::string* error = nullptr);

} // namespace facile::ui
