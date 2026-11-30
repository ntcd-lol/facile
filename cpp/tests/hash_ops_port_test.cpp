#include "facile/protocol/hash_ops.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace {

bool check(bool ok, const char* what) {
  if (!ok) std::cerr << what << "\n";
  return ok;
}

using facile::protocol::HashCode;
using facile::protocol::HashOps;
using facile::protocol::RecordHash;
using facile::protocol::crc32c;

} // namespace

int main() {
  bool ok = true;

  // RFC 3720 CRC-32C check value and two long payloads.
  std::array<std::uint8_t, 32> ones{};
  ones.fill(0xFF);
  ok &= check(crc32c(std::string_view{"123456789"}) == 0xE3069283u &&
                  crc32c(std::array<std::uint8_t, 32>{}) == 0x8A9136AAu &&
                  crc32c(ones) == 0x62A8AB43u,
              "crc32c check values");

  // Fixed tags: crc32c of [1], [2,3], [4,5].
  ok &= check(HashOps::empty().as_int() == -1609117614 &&
                  HashOps::empty_map().as_int() == -982207288 &&
                  HashOps::empty_list().as_int() == -1978007022,
              "fixed tag hashes");

  // Primitives: tag byte + little-endian payload.
  ok &= check(HashOps::create_int(1).as_int() == 1565579036 &&
                  HashOps::create_short(-2).as_int() == 162015414 &&
                  HashOps::create_byte(-1).as_int() == 903050673,
              "integer hashes");
  ok &= check(HashOps::create_f32(1.0f).as_int() == 1694772624 &&
                  HashOps::create_double(0x3FE0000000000000ull).as_int() == 261504119,
              "float/double raw bit hashes");

  // Strings: UTF-16 length then units; asBytes is little-endian.
  ok &= check(HashOps::create_string("ab").as_int() == 1228822133 &&
                  HashOps::create_string("ab").as_bytes() ==
                      std::array<std::uint8_t, 4>{0x75, 0x56, 0x3E, 0x49} &&
                  // Explicit UTF-8 bytes: an MSVC UCN becomes "??" in a narrow
                  // literal, while Rust's encode_utf16 gives D83D DE00.
                  HashOps::create_string(std::string_view{"\xF0\x9F\x98\x80"}).as_int() == 1515787531 &&
                  HashOps::create_string_units({0xD83D, 0xDE00}).as_int() == 1515787531,
              "string hashes");

  ok &= check(HashOps::create_boolean(true).as_int() == -1019818302 &&
                  HashOps::create_boolean(false).as_int() == 828198337,
              "boolean hashes");

  // Lists keep order; an empty list hashes as [4,5].
  ok &= check(HashOps::create_list({HashOps::create_int(1), HashOps::create_int(2),
                                    HashOps::create_int(3)}).as_int() == -1179931408 &&
                  HashOps::create_list({}).as_int() == -1978007022,
              "list hashes");

  // Maps sort entries by unsigned (key, value) hashes; RecordHash builds a map.
  const HashCode a{HashOps::create_string("a")};
  const HashCode b{HashOps::create_string("b")};
  const auto ab = HashOps::create_map({{b, HashOps::create_int(2)}, {a, HashOps::create_int(1)}});
  ok &= check(ab.as_int() == 837818764 &&
                  HashOps::create_map({{a, HashOps::create_int(1)}, {b, HashOps::create_int(2)}}) == ab &&
                  RecordHash{}.field("a", HashOps::create_int(1))
                         .field("b", HashOps::create_int(2)).build() == ab &&
                  RecordHash{}.optional("x", std::nullopt).build() == HashOps::empty_map(),
              "map sorting and record builder");

  // NbtOps.convertTo: a CompoundTag.CODEC payload and a text component's bool key.
  facile::core::nbt::Compound fields;
  fields["n"] = facile::core::nbt::Tag::int_(7);
  fields["flag"] = facile::core::nbt::Tag::byte(1);
  fields["s"] = facile::core::nbt::Tag::string("hi");
  fields["l"] = facile::core::nbt::Tag::list(facile::core::nbt::List{facile::core::nbt::Tag::byte(1)});
  fields["ia"] = facile::core::nbt::Tag{std::vector<std::int32_t>{1, 2}};
  fields["d"] = facile::core::nbt::Tag{static_cast<double>(0.5)};
  const auto bold = facile::core::nbt::Tag::compound(
      {{"bold", facile::core::nbt::Tag::byte(1)}});
  ok &= check(HashOps::from_nbt(facile::core::nbt::Tag::compound(std::move(fields))).as_int() ==
                      675583264 &&
                  HashOps::from_nbt(bold, {"bold"}).as_int() == -2057994318 &&
                  HashOps::from_nbt(bold).as_int() == 1937635257,
              "NBT conversion and boolean keys");

  // Array tags: [14,1,2,3,15], [16,1,0,0,0,2,0,0,0,17], [18,1,0,...,19].
  ok &= check(HashOps::create_byte_list({1, 2, 3}).as_int() == -391352252 &&
                  HashOps::create_int_list({1, 2}).as_int() == 138504971 &&
                  HashOps::from_nbt(facile::core::nbt::Tag{std::vector<std::int32_t>{1, 2}})
                      .as_int() == 138504971 &&
                  HashOps::from_nbt(facile::core::nbt::Tag{std::vector<std::int64_t>{1}})
                      .as_int() == 169362719,
              "array hashes");

  if (!ok) return 1;
  std::cout << "ok\n";
  return 0;
}
