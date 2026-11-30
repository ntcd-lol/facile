#include "facile/world/compression.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

std::vector<std::uint8_t> from_hex(std::string_view hex) {
  std::vector<std::uint8_t> bytes;
  bytes.reserve(hex.size() / 2);
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
    const auto nibble = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      return -1;
    };
    const int high = nibble(hex[i]);
    const int low = nibble(hex[i + 1]);
    if (high < 0 || low < 0) {
      std::cerr << "bad hex fixture\n";
      ++failures;
      return {};
    }
    bytes.push_back(static_cast<std::uint8_t>((high << 4) | low));
  }
  return bytes;
}

std::vector<std::uint8_t> bytes_of(std::string_view text) {
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

std::string as_string(std::span<const std::uint8_t> bytes) {
  return std::string(bytes.begin(), bytes.end());
}

std::vector<std::uint8_t> fox_pattern() {
  const std::string pattern = "the quick brown fox jumps over the lazy dog. ";
  std::string text;
  while (text.size() < 1024) text += pattern;
  text.resize(1024);
  return bytes_of(text);
}

std::vector<std::uint8_t> deterministic_bytes(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>((i * 37 + 11) & 0xFF);
  }
  return bytes;
}

template <class Fn>
bool throws(Fn&& fn) {
  try {
    fn();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

void test_codec_table() {
  using facile::world::Compression;
  check(facile::world::compression_from_u8(1) == Compression::Gzip, "id 1 is gzip");
  check(facile::world::compression_from_u8(2) == Compression::Zlib, "id 2 is deflate");
  check(facile::world::compression_from_u8(3) == Compression::None, "id 3 is none");
  check(facile::world::compression_from_u8(4) == Compression::Lz4, "id 4 is lz4");
  check(!facile::world::compression_try_from_u8(0).has_value(), "id 0 is invalid");
  check(!facile::world::compression_try_from_u8(5).has_value(), "id 5 is invalid");
  check(facile::world::compression_name(Compression::Zlib) == "deflate", "zlib is called deflate");
  check(throws([] { (void)facile::world::compression_from_u8(9); }), "unknown id throws");
}

void test_zlib_decode() {
  using facile::world::Compression;
  // Produced by Python 3 zlib.compress(level 6): fixed-Huffman stream.
  const auto small = from_hex("789ccb48cdc9c957c8402701680308b1");
  check(as_string(facile::world::compression_decode(Compression::Zlib, small, 1 << 20)) ==
            "hello hello hello hello",
        "zlib fixed-Huffman stream decodes");

  // Dynamic-Huffman stream: repeated text makes real zlib pick dynamic codes.
  const auto dynamic = from_hex(
      "789c2bc94855282ccd4cce56482aca2fcf5348cbaf50c82acd2d2856c82f4b2d5228c94855c849acaa5448c94fd7"
      "03f346158f2a1e555c3e5c140300b08572e9");
  const auto pattern = fox_pattern();
  const auto decoded = facile::world::compression_decode(Compression::Zlib, dynamic, 1 << 20);
  check(decoded == pattern, "zlib dynamic-Huffman stream decodes");

  // Stored-block stream written by zlib itself (level 0).
  const auto stored = from_hex(
      "7801012e00d1ff73746f72656420626c6f636b207061796c6f616420666f722074686520726567696f6e2063"
      "6f646563207465737497491131");
  check(as_string(facile::world::compression_decode(Compression::Zlib, stored, 1 << 20)) ==
            "stored block payload for the region codec test",
        "zlib stored-block stream decodes");

  const auto empty = from_hex("789c030000000001");
  check(facile::world::compression_decode(Compression::Zlib, empty, 16).empty(),
        "zlib empty stream decodes to nothing");
}

void test_gzip_decode() {
  using facile::world::Compression;
  const auto dynamic = from_hex(
      "1f8b08000000000000ff2bc94855282ccd4cce56482aca2fcf5348cbaf50c82acd2d2856c82f4b2d5228c94855"
      "c849acaa5448c94fd703f346158f2a1e555c3e5c140300be11de4400040000");
  check(facile::world::compression_decode(Compression::Gzip, dynamic, 1 << 20) == fox_pattern(),
        "gzip dynamic-Huffman stream decodes");

  // Two concatenated members, as MultiGzDecoder accepts.
  const auto multiple = from_hex(
      "1f8b08000000000000ff4bcb2c2a2e51c84dcd4d4a2d0200a2f0308a0c0000001f8b08000000000000ff2b4e4d"
      "cecf4b51c84dcd4d4a2d02002474fa9f0d000000");
  check(as_string(facile::world::compression_decode(Compression::Gzip, multiple, 1 << 20)) ==
            "first membersecond member",
        "gzip concatenated members decode");

  // FNAME flag set: the header parser must skip the file name.
  const auto named = from_hex(
      "1f8b08080000000002ff6368756e6b2e64617400cb4bcc4d4d51c84dcd4d4a2d0200acb73b430c000000");
  check(as_string(facile::world::compression_decode(Compression::Gzip, named, 1 << 20)) ==
            "named member",
        "gzip stream with a file name decodes");

  // zlib's level-0 gzip stream (stored block, XFL/OS differ from our writer).
  const auto stored = from_hex(
      "1f8b080000000000040a012e00d1ff73746f72656420626c6f636b207061796c6f616420666f722074686520"
      "726567696f6e20636f64656320746573745bde5d9b2e000000");
  check(as_string(facile::world::compression_decode(Compression::Gzip, stored, 1 << 20)) ==
            "stored block payload for the region codec test",
        "gzip stored-block stream decodes");
}

void test_round_trips() {
  using facile::world::Compression;
  const std::vector<std::uint8_t> samples[] = {
      {}, bytes_of("a"), deterministic_bytes(768), deterministic_bytes(200000)};
  for (const auto& sample : samples) {
    for (const Compression codec : {Compression::None, Compression::Zlib, Compression::Gzip}) {
      const auto encoded = facile::world::compression_encode(codec, sample);
      const auto decoded = facile::world::compression_decode(codec, encoded, sample.size() + 1);
      check(decoded == sample, "encode/decode round trip keeps the payload");
      if (sample.size() > 1) {
        check(throws([&] {
                (void)facile::world::compression_decode(codec, encoded, sample.size() - 1);
              }),
              "decoded size cap is enforced");
      }
    }
  }

  // A little over one 16-bit stored-block length.
  const auto long_sample = deterministic_bytes(70000);
  const auto zlib = facile::world::compression_encode(Compression::Zlib, long_sample);
  check(facile::world::compression_decode(Compression::Zlib, zlib, long_sample.size()) ==
            long_sample,
        "stored DEFLATE splits around 65535 bytes");
}

void test_limits() {
  using facile::world::Compression;
  const auto dynamic = from_hex(
      "789c2bc94855282ccd4cce56482aca2fcf5348cbaf50c82acd2d2856c82f4b2d5228c94855c849acaa5448c94fd7"
      "03f346158f2a1e555c3e5c140300b08572e9");
  check(throws([&] { (void)facile::world::compression_decode(Compression::Zlib, dynamic, 1023); }),
        "zlib output cap rejects one byte short");
  check(facile::world::compression_decode(Compression::Zlib, dynamic, 1024) == fox_pattern(),
        "zlib output cap allows the exact size");

  check(throws([&] {
          (void)facile::world::compression_decode(Compression::None, bytes_of("abcdef"), 5);
        }),
        "identity codec enforces the cap");

  std::vector<std::uint8_t> target = bytes_of("prefix:");
  const auto small = from_hex("789ccb48cdc9c957c8402701680308b1");
  facile::world::compression_decode_into(Compression::Zlib, small, 64, target);
  check(as_string(target) == "prefix:hello hello hello hello",
        "decode_into appends to the existing bytes");
  check(throws([&] {
          facile::world::compression_decode_into(Compression::Zlib, small, 6, target);
        }),
        "decode_into counts the bytes already in the buffer");
}

void test_corrupt_streams() {
  using facile::world::Compression;
  const auto small = from_hex("789ccb48cdc9c957c8402701680308b1");

  auto bad_header = small;
  bad_header[0] = 0x79;
  check(throws([&] { (void)facile::world::compression_decode(Compression::Zlib, bad_header, 64); }),
        "bad zlib header is rejected");

  auto bad_adler = small;
  bad_adler.back() ^= 0xFF;
  check(throws([&] { (void)facile::world::compression_decode(Compression::Zlib, bad_adler, 64); }),
        "bad zlib adler32 is rejected");

  auto truncated = small;
  truncated.resize(truncated.size() - 2);
  check(throws([&] { (void)facile::world::compression_decode(Compression::Zlib, truncated, 64); }),
        "truncated zlib stream is rejected");

  const auto gzip = from_hex(
      "1f8b08000000000000ff2bc94855282ccd4cce56482aca2fcf5348cbaf50c82acd2d2856c82f4b2d5228c94855c8"
      "49acaa5448c94fd703f346158f2a1e555c3e5c140300be11de4400040000");
  auto bad_crc = gzip;
  bad_crc[bad_crc.size() - 8] ^= 0xFF;
  check(throws([&] { (void)facile::world::compression_decode(Compression::Gzip, bad_crc, 1 << 20); }),
        "bad gzip crc is rejected");

  auto bad_magic = gzip;
  bad_magic[1] = 0x8C;
  check(throws([&] { (void)facile::world::compression_decode(Compression::Gzip, bad_magic, 1 << 20); }),
        "bad gzip magic is rejected");

  check(throws([] {
          (void)facile::world::compression_decode(Compression::Lz4, bytes_of("x"), 8);
        }),
        "LZ4 reports that it is not implemented");
}

void test_region_file_version() {
  using facile::world::Compression;
  using facile::world::RegionFileVersion;
  check(RegionFileVersion::selected() == Compression::Zlib, "default codec is deflate");
  check(RegionFileVersion::configure("gzip"), "gzip is a known name");
  check(RegionFileVersion::selected() == Compression::Gzip, "configure selects gzip");
  check(!RegionFileVersion::configure("brotli"), "unknown name is rejected");
  check(RegionFileVersion::selected() == Compression::Gzip, "unknown name keeps the selection");
  check(RegionFileVersion::configure("deflate"), "deflate is a known name");
  check(RegionFileVersion::selected() == Compression::Zlib, "selection returns to deflate");
  // `none` and `lz4` are the remaining names, in vanilla's order.
  check(RegionFileVersion::configure("none"), "none is a known name");
  check(RegionFileVersion::selected() == Compression::None, "configure selects none");
  RegionFileVersion::set(Compression::Zlib);
}

} // namespace

int main() {
  test_codec_table();
  test_zlib_decode();
  test_gzip_decode();
  test_round_trips();
  test_limits();
  test_corrupt_streams();
  test_region_file_version();

  if (failures != 0) {
    std::cerr << failures << " checks failed\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
