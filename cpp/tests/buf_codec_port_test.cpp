#include "facile/protocol/buf_codec.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

template <class F>
bool throws_buffer_error(F&& f) {
  try {
    f();
  } catch (const facile::protocol::BufferError&) {
    return true;
  }
  return false;
}

} // namespace

int main() {
  using namespace facile::protocol;
  using Bytes = std::vector<std::uint8_t>;
  const auto bad = [](const char* what) {
    std::cerr << what << '\n';
    return 1;
  };

  // 1. VarInt examples from wiki.vg / VarInt.java in the Rust suite.
  struct VarCase { std::int32_t value; Bytes bytes; };
  const VarCase var_cases[] = {
      {0, {0x00}}, {1, {0x01}}, {127, {0x7F}}, {128, {0x80, 0x01}},
      {255, {0xFF, 0x01}}, {25565, {0xDD, 0xC7, 0x01}},
      {2097151, {0xFF, 0xFF, 0x7F}},
      {std::numeric_limits<std::int32_t>::max(), {0xFF, 0xFF, 0xFF, 0xFF, 0x07}},
      {-1, {0xFF, 0xFF, 0xFF, 0xFF, 0x0F}},
      {std::numeric_limits<std::int32_t>::min(), {0x80, 0x80, 0x80, 0x80, 0x08}},
  };
  for (const auto& c : var_cases) {
    Writer w;
    w.varint(c.value);
    if (w.data != c.bytes) return bad("varint bytes");
    Reader r{w.data};
    if (r.varint() != c.value || r.remaining() != 0) return bad("varint read");
    if (varint_size(c.value) != c.bytes.size()) return bad("varint size");
  }
  const Bytes six_ff(6, 0xFF);
  if (!throws_buffer_error([&] { Reader r{six_ff}; (void)r.varint(); })) return bad("varint max");

  // 2. VarLong examples, including the ten-group limit.
  struct LongCase { std::int64_t value; Bytes bytes; };
  const Bytes ff8(8, 0xFF);
  const Bytes ff9(9, 0xFF);
  const Bytes eighty9(9, 0x80);
  const LongCase long_cases[] = {
      {0, {0x00}},
      {2147483647, {0xFF, 0xFF, 0xFF, 0xFF, 0x07}},
      {std::numeric_limits<std::int64_t>::max(), [&] { Bytes b = ff8; b.push_back(0x7F); return b; }()},
      {-1, [&] { Bytes b = ff9; b.push_back(0x01); return b; }()},
      {std::numeric_limits<std::int64_t>::min(), [&] { Bytes b = eighty9; b.push_back(0x01); return b; }()},
  };
  for (const auto& c : long_cases) {
    Writer w;
    w.varlong(c.value);
    if (w.data != c.bytes) return bad("varlong bytes");
    Reader r{w.data};
    if (r.varlong() != c.value || r.remaining() != 0) return bad("varlong read");
  }
  const Bytes eleven_ff(11, 0xFF);
  if (!throws_buffer_error([&] { Reader r{eleven_ff}; (void)r.varlong(); })) return bad("varlong max");

  // 3. Zigzag mapping carried by the same varint/varlong wire form.
  struct ZigCase { std::int32_t value; Bytes bytes; };
  const ZigCase zig_cases[] = {
      {0, {0x00}}, {-1, {0x01}}, {1, {0x02}}, {-2, {0x03}},
      {std::numeric_limits<std::int32_t>::max(), {0xFE, 0xFF, 0xFF, 0xFF, 0x0F}},
      {std::numeric_limits<std::int32_t>::min(), {0xFF, 0xFF, 0xFF, 0xFF, 0x0F}},
  };
  for (const auto& c : zig_cases) {
    Writer w;
    w.zigzag_varint(c.value);
    if (w.data != c.bytes) return bad("zigzag bytes");
    Reader r{w.data};
    if (r.zigzag_varint() != c.value) return bad("zigzag read");
  }
  Writer zig64;
  zig64.zigzag_varlong(std::numeric_limits<std::int64_t>::min());
  Bytes expected_zig64 = ff9;
  expected_zig64.push_back(0x01);
  if (zig64.data != expected_zig64) return bad("zigzag 64 bytes");
  Reader zig64_reader{zig64.data};
  if (zig64_reader.zigzag_varlong() != std::numeric_limits<std::int64_t>::min()) return bad("zigzag 64 read");

  // 4. Big-endian fixed widths and UUIDs.
  Writer fixed;
  fixed.i16(-2);
  fixed.u32(0x01020304);
  fixed.f32(1.0f);
  if (fixed.data != Bytes({0xFF, 0xFE, 1, 2, 3, 4, 0x3F, 0x80, 0, 0})) return bad("fixed bytes");
  Reader fixed_reader{fixed.data};
  if (fixed_reader.i16() != -2 || fixed_reader.u32() != 0x01020304 || fixed_reader.f32() != 1.0f ||
      fixed_reader.remaining() != 0) return bad("fixed read");
  UuidBytes id{};
  for (std::size_t i = 0; i < id.size(); ++i) id[i] = static_cast<std::uint8_t>(i + 1);
  Writer uuid_writer;
  uuid_writer.uuid(id);
  if (uuid_writer.data != Bytes({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}))
    return bad("uuid bytes");
  Reader uuid_reader{uuid_writer.data};
  if (uuid_reader.uuid() != id) return bad("uuid read");

  // 5. Bounded reads leave the cursor alone on failure.
  const Bytes three{0x03};
  std::string count_error;
  try {
    Reader r{three};
    (void)r.count(2);
  } catch (const BufferError& e) {
    count_error = e.what();
  }
  if (count_error != "3 elements is more than allowed 2") return bad("count error");
  const Bytes two_bytes{0xAA, 0xBB};
  Reader short_reader{two_bytes};
  if (!throws_buffer_error([&] { (void)short_reader.bytes(3); }) || short_reader.position() != 0)
    return bad("bytes bound");
  Writer array_writer;
  array_writer.byte_array(Bytes{0xAA, 0xBB});
  if (array_writer.data != Bytes({0x02, 0xAA, 0xBB})) return bad("byte array bytes");
  Reader array_reader{array_writer.data};
  if (array_reader.byte_array(2) != Bytes({0xAA, 0xBB}) || array_reader.remaining() != 0)
    return bad("byte array read");
  const Bytes one{0x02};
  if (!throws_buffer_error([&] { Reader r{one}; (void)r.fixed_longs(1); }))
    return bad("fixed longs bound");

  // 6. String length prefix is bytes, but the limit counts UTF-16 units.
  const std::string hello = "h\xC3\xA9llo";
  Writer string_writer;
  string_writer.string(hello);
  if (string_writer.data != Bytes({0x06, 'h', 0xC3, 0xA9, 'l', 'l', 'o'})) return bad("string bytes");
  Reader string_reader{string_writer.data};
  if (string_reader.string(16) != hello || string_reader.remaining() != 0) return bad("string read");
  // Rust's suite uses eight emoji: 32 bytes, but 16 UTF-16 units.
  const std::string emoji = "\xF0\x9F\x98\x80";
  std::string emojis;
  for (int i = 0; i < 8; ++i) emojis += emoji;
  Writer emoji_writer;
  emoji_writer.string(emojis);
  const Bytes expected_emoji{
      0x20, 0xF0, 0x9F, 0x98, 0x80, 0xF0, 0x9F, 0x98, 0x80,
      0xF0, 0x9F, 0x98, 0x80, 0xF0, 0x9F, 0x98, 0x80,
      0xF0, 0x9F, 0x98, 0x80, 0xF0, 0x9F, 0x98, 0x80,
      0xF0, 0x9F, 0x98, 0x80, 0xF0, 0x9F, 0x98, 0x80};
  if (emoji_writer.data != expected_emoji) return bad("emoji bytes");
  Reader emoji_ok{emoji_writer.data};
  if (emoji_ok.string(16) != emojis || emoji_ok.remaining() != 0) return bad("utf16 units 16");
  Reader emoji_bad{emoji_writer.data};
  if (!throws_buffer_error([&] { (void)emoji_bad.string(15); }) || emoji_bad.position() != 33)
    return bad("utf16 units 15");
  // A one-unit limit rejects the 32-byte length before decoding.
  Reader emoji_count_bad{emoji_writer.data};
  if (!throws_buffer_error([&] { (void)emoji_count_bad.string(1); }) || emoji_count_bad.position() != 1)
    return bad("emoji byte bound");

  // 7. Java replacement decoding and its cursor behaviour.
  const Bytes surrogate{Bytes{0x03, 0xED, 0xA0, 0x80}};
  Reader surrogate_reader{surrogate};
  if (surrogate_reader.string(1) != "\xEF\xBF\xBD" || surrogate_reader.position() != 4)
    return bad("surrogate replacement");
  const Bytes overlong{Bytes{0x03, 0xE0, 0x80, 0x80}};
  Reader overlong_reader{overlong};
  if (overlong_reader.string(16) != "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD")
    return bad("overlong replacement");
  const Bytes truncated{Bytes{0x03, 0xF0, 0x9F, 0x98}};
  Reader truncated_reader{truncated};
  if (truncated_reader.string(16) != "\xEF\xBF\xBD") return bad("truncated replacement");
  const Bytes bad_surrogates{0x02, 0xFF, 0xFF, 0x2A};
  const Bytes bad_length_bytes{0x04, 0xFF, 0xFF, 0xFF, 0xFF};
  const Bytes missing_bytes{0x02, 0xFF};
  Reader two_bad{bad_surrogates};
  if (!throws_buffer_error([&] { (void)two_bad.string(1); }) || two_bad.position() != 3 ||
      two_bad.u8() != 0x2A) return bad("replacement length limit");
  Reader bad_length{bad_length_bytes};
  if (!throws_buffer_error([&] { (void)bad_length.string(1); }) || bad_length.position() != 1)
    return bad("string length bound");
  Reader missing{missing_bytes};
  if (!throws_buffer_error([&] { (void)missing.string(1); }) || missing.position() != 1)
    return bad("string truncation bound");

  // 8. Composite codecs: BlockPos, BitSet, list and optional.
  const std::array<std::int32_t, 3> pos{1, 2, 3};
  if (pack_block_pos(pos) != ((std::int64_t{1} << 38) | (std::int64_t{3} << 12) | 2))
    return bad("block pos pack");
  Writer pos_writer;
  Pos::write(pos, pos_writer);
  if (pos_writer.data != Bytes({0, 0, 0, 0x40, 0, 0, 0x30, 0x02})) return bad("block pos bytes");
  Reader pos_reader{pos_writer.data};
  if (Pos::read(pos_reader) != pos) return bad("block pos read");
  std::vector<std::uint8_t> bits(4, 0);
  set_bit(bits, 3);
  set_bit(bits, 9);
  Writer bit_writer;
  BitSet::write(bits, bit_writer);
  if (bit_writer.data != Bytes({0x02, 0x08, 0x02})) return bad("bitset bytes");
  Reader bit_reader{bit_writer.data};
  const auto read_bits = BitSet::read(bit_reader);
  if (!bit(read_bits, 3) || !bit(read_bits, 9) || bit(read_bits, 4) || bit(read_bits, 100))
    return bad("bitset read");
  Writer list_writer;
  List<VarInt>::write(std::vector<std::int32_t>{1, 300, -1}, list_writer);
  if (list_writer.data != Bytes({0x03, 0x01, 0xAC, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F}))
    return bad("list bytes");
  Reader list_reader{list_writer.data};
  if (List<VarInt>::read(list_reader) != std::vector<std::int32_t>({1, 300, -1})) return bad("list read");
  Writer opt_writer;
  OptVarInt::write(std::nullopt, opt_writer);
  OptVarInt::write(std::optional<std::int32_t>(0), opt_writer);
  if (opt_writer.data != Bytes({0x00, 0x01})) return bad("optional varint bytes");

  // 9. Low-precision velocity and packed angles.
  Writer lp_writer;
  LpVec3::write(std::array<double, 3>{0.0, 1e-9, 0.0}, lp_writer);
  if (lp_writer.data != Bytes({0x00})) return bad("lp vec zero");
  const double tolerance = 40.0 / 32766.0;
  const auto velocity = LpVec3::quantize(std::array<double, 3>{0.1, -0.2, 0.3});
  for (std::size_t i = 0; i < 3; ++i) {
    const double original[] = {0.1, -0.2, 0.3};
    if (std::abs(velocity[i] - original[i]) > tolerance) return bad("lp vec precision");
  }
  if (pack_degrees(90.0f) != 64 || pack_degrees(-90.0f) != -64 ||
      pack_degrees(180.0f) != -128 || unpack_degrees(64) != 90.0f)
    return bad("degrees");

  std::cout << "ok\n";
  return 0;
}
