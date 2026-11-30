#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>
#include <string_view>

namespace facile::world {

// Region codecs, ported from horizon-world compression.rs (identity subset; gzip/zlib/lz4 stream codecs TODO).
enum class Compression : std::uint8_t { Gzip = 1, Zlib = 2, None = 3, Lz4 = 4 };

inline constexpr std::string_view kRegionFileNames[4] = {"gzip", "deflate", "none", "lz4"};

[[nodiscard]] inline Compression compression_from_u8(std::uint8_t v) {
  switch (v) { case 1: return Compression::Gzip; case 2: return Compression::Zlib; case 3: return Compression::None; case 4: return Compression::Lz4; default: throw std::invalid_argument("unsupported region compression ID"); }
}

// Compression::None codec (identity); gzip/zlib/lz4 stream codecs require third-party libs (TODO).
[[nodiscard]] inline std::vector<std::uint8_t> compression_none_encode(const std::vector<std::uint8_t>& bytes) { return bytes; }
[[nodiscard]] inline std::vector<std::uint8_t> compression_none_decode(const std::vector<std::uint8_t>& bytes, std::size_t max_output) {
  if (bytes.size() > max_output) throw std::invalid_argument("decompression limit exceeded");
  return bytes;
}

} // namespace facile::world
