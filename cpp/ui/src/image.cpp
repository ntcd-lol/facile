#include "facile/ui/image.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include "../../third_party/stb_image.h"

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>

namespace facile::ui {
namespace {

bool fail(Image& out, std::string* error, std::string message) {
  out = Image{};
  if (error != nullptr) *error = std::move(message);
  return false;
}

std::string describe_error(const char* reason) {
  return reason != nullptr ? reason : "unknown stb_image error";
}

} // namespace

bool load_png(const std::filesystem::path& path, Image& out, std::string* error) {
  std::FILE* raw_file = nullptr;
#if defined(_WIN32)
  const errno_t open_errno = _wfopen_s(&raw_file, path.c_str(), L"rb");
#else
  raw_file = std::fopen(path.c_str(), "rb");
  const int open_errno = raw_file == nullptr ? errno : 0;
#endif
  if (raw_file == nullptr) {
#if defined(_WIN32)
    char message[128] = {};
    strerror_s(message, sizeof(message), open_errno);
    const std::string reason = message;
#else
    const std::string reason = std::strerror(open_errno);
#endif
    return fail(out, error, "failed to open PNG '" + path.string() + "': " + reason);
  }
  std::unique_ptr<std::FILE, decltype(&std::fclose)> file(raw_file, &std::fclose);

  int width = 0;
  int height = 0;
  int channels = 0;
  std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
      stbi_load_from_file(file.get(), &width, &height, &channels, 4), &stbi_image_free);
  if (!pixels) {
    return fail(out, error, "failed to decode PNG '" + path.string() + "': " + describe_error(stbi_failure_reason()));
  }

  constexpr std::size_t bytes_per_pixel = 4U;
  const auto w = static_cast<std::size_t>(width);
  const auto h = static_cast<std::size_t>(height);
  if (width <= 0 || height <= 0 || w > std::numeric_limits<std::size_t>::max() / bytes_per_pixel / h) {
    return fail(out, error, "failed to decode PNG '" + path.string() + "': invalid image dimensions");
  }
  const std::size_t image_bytes = w * h * bytes_per_pixel;

  out.width = width;
  out.height = height;
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(pixels.get());
  out.rgba.assign(bytes, bytes + image_bytes);
  return true;
}

} // namespace facile::ui
