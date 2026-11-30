#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace facile::world {

// Region codecs, ported from horizon-world compression.rs.
//
// Gzip and Zlib are self-contained: a DEFLATE decoder and a stored-block
// encoder, so a region file written here is readable by Java and a vanilla
// region file is readable here. Lz4 is declared (region files may carry id 4)
// but is not implemented yet and reports a clear error instead of guessing.
enum class Compression : std::uint8_t { Gzip = 1, Zlib = 2, None = 3, Lz4 = 4 };

inline constexpr std::array<std::string_view, 4> kRegionFileNames = {"gzip", "deflate", "none",
                                                                    "lz4"};

[[nodiscard]] inline Compression compression_from_u8(std::uint8_t v) {
  switch (v) {
    case 1: return Compression::Gzip;
    case 2: return Compression::Zlib;
    case 3: return Compression::None;
    case 4: return Compression::Lz4;
    default: throw std::invalid_argument("unsupported region compression ID");
  }
}

[[nodiscard]] inline std::optional<Compression> compression_try_from_u8(std::uint8_t v) {
  switch (v) {
    case 1: return Compression::Gzip;
    case 2: return Compression::Zlib;
    case 3: return Compression::None;
    case 4: return Compression::Lz4;
    default: return std::nullopt;
  }
}

[[nodiscard]] constexpr std::string_view compression_name(Compression compression) {
  return kRegionFileNames[static_cast<std::size_t>(compression) - 1];
}

// RegionFileVersion.selected / configure: the codec every region file written
// from now on uses. Unknown names leave the current selection untouched, as
// vanilla logs the value and keeps going.
class RegionFileVersion {
 public:
  [[nodiscard]] static Compression selected();
  [[nodiscard]] static bool configure(std::string_view name);
  static void set(Compression compression);
};

// Decompresses a region payload. `max_output` is a hard cap on the result
// (vanilla uses 64 MiB for chunk records); a stream that would grow past it is
// rejected rather than resized into.
[[nodiscard]] std::vector<std::uint8_t> compression_decode(Compression compression,
                                                           std::span<const std::uint8_t> bytes,
                                                           std::size_t max_output);
void compression_decode_into(Compression compression, std::span<const std::uint8_t> bytes,
                             std::size_t max_output, std::vector<std::uint8_t>& output);

// Compresses a region payload. Gzip/Zlib use stored DEFLATE blocks: always
// valid and byte-exact on decode, just larger than a real deflate encoder.
[[nodiscard]] std::vector<std::uint8_t> compression_encode(Compression compression,
                                                           std::span<const std::uint8_t> bytes);

// Identity codec (Compression::None), kept under its old name.
[[nodiscard]] inline std::vector<std::uint8_t> compression_none_encode(
    const std::vector<std::uint8_t>& bytes) {
  return bytes;
}

[[nodiscard]] inline std::vector<std::uint8_t> compression_none_decode(
    const std::vector<std::uint8_t>& bytes, std::size_t max_output) {
  if (bytes.size() > max_output) throw std::invalid_argument("decompression limit exceeded");
  return bytes;
}

} // namespace facile::world
