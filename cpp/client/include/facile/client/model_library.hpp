#pragma once

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace facile::client::model_library {

inline bool is_valid_asset_segment_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

inline bool is_valid_asset_path_char(char c) { return is_valid_asset_segment_char(c) || c == '/'; }

// Ported from horizon-client-render/src/model_library.rs RootAssets::read_text validation.
// Only a resource location's characters, and no `.`/`..` step: an .obj's `mtllib` names its
// .mtl as raw text, so it must not reach a file outside the content root.
inline bool is_valid_asset_location(std::string_view location) {
  auto colon = location.find(':');
  if (colon == std::string_view::npos) return false;
  std::string_view ns = location.substr(0, colon);
  std::string_view path = location.substr(colon + 1);
  if (ns.empty() || ns == "." || ns == "..") return false;
  for (char c : ns) if (!is_valid_asset_segment_char(c)) return false;
  for (char c : path) if (!is_valid_asset_path_char(c)) return false;
  // no empty / . / .. path segments
  std::size_t start = 0;
  while (start <= path.size()) {
    std::size_t end = path.find('/', start);
    if (end == std::string_view::npos) end = path.size();
    std::string_view part = path.substr(start, end - start);
    if (part.empty() || part == "." || part == "..") return false;
    if (end == path.size()) break;
    start = end + 1;
  }
  return true;
}

inline std::optional<std::filesystem::path> resolve_asset_path(const std::filesystem::path& root,
                                                               std::string_view location) {
  if (!is_valid_asset_location(location)) return std::nullopt;
  auto colon = location.find(':');
  std::string_view ns = location.substr(0, colon);
  std::string_view path = location.substr(colon + 1);
  return root / "assets" / std::filesystem::path(std::string(ns)) / std::filesystem::path(std::string(path));
}

inline std::optional<std::string> read_asset_text(const std::filesystem::path& root, std::string_view location) {
  auto p = resolve_asset_path(root, location);
  if (!p) return std::nullopt;
  std::ifstream f(*p, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

} // namespace facile::client::model_library
