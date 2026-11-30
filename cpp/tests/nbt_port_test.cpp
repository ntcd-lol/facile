// Ported NBT behaviour tests, mirroring horizon-world/src/nbt.rs's module tests:
// modified UTF-8, mixed-list wrappers, NaN canonicalization, limits, SNBT,
// duplicate keys and structural comparison.

#include "facile/core/nbt.hpp"

#include <bit>
#include <cstdint>
#include <iostream>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

int failures = 0;

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (!(cond)) {                                                        \
      std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n";           \
      ++failures;                                                         \
    }                                                                     \
  } while (0)

using facile::core::nbt::Compound;
using facile::core::nbt::Error;
using facile::core::nbt::Limits;
using facile::core::nbt::List;
using facile::core::nbt::NamedTag;
using facile::core::nbt::Tag;
using facile::core::nbt::Type;

std::vector<std::uint8_t> bytes_of(std::initializer_list<int> values) {
  std::vector<std::uint8_t> out;
  out.reserve(values.size());
  for (const int v : values) out.push_back(static_cast<std::uint8_t>(v));
  return out;
}

std::optional<NamedTag> read_file(std::span<const std::uint8_t> bytes,
                                  const Limits& limits = Limits{}, Error* error = nullptr) {
  return facile::core::nbt::read_named(bytes, limits, error);
}

std::optional<Tag> read_net(std::span<const std::uint8_t> bytes,
                            const Limits& limits = Limits{}, Error* error = nullptr) {
  return facile::core::nbt::read_network(bytes, limits, error);
}

void test_modified_utf8() {
  auto round = [](std::string_view in) {
    auto encoded = facile::core::nbt::encode_modified_utf8(in);
    if (!encoded) return std::optional<std::string>();
    return facile::core::nbt::decode_modified_utf8(std::span<const std::uint8_t>(*encoded));
  };

  CHECK(round("abc") == std::optional<std::string>("abc"));

  // U+0000 is the two-byte overlong C0 80 in Java's modified UTF-8.
  const std::string with_nul("a\0b", 3);
  auto nul = facile::core::nbt::encode_modified_utf8(with_nul);
  CHECK(nul.has_value());
  CHECK(nul && *nul == bytes_of({0x61, 0xC0, 0x80, 0x62}));
  CHECK(round(with_nul) == std::optional<std::string>(with_nul));

  // BMP and astral code points round-trip through UTF-16.
  CHECK(round("h\xC3\xA9llo") == std::optional<std::string>("h\xC3\xA9llo"));
  CHECK(round("\xF0\x9F\x98\x80") == std::optional<std::string>("\xF0\x9F\x98\x80"));

  // An unpaired surrogate survives as WTF-8.
  const std::string unpaired("\xED\xA0\x80", 3); // U+D800
  CHECK(round(unpaired) == std::optional<std::string>(unpaired));

  // Reading accepts the overlong NUL that writeUTF produces.
  auto decoded = facile::core::nbt::decode_modified_utf8(bytes_of({0xC0, 0x80}));
  CHECK(decoded.has_value());
  CHECK(decoded && decoded->size() == 1 && (*decoded)[0] == '\0');

  // Malformed bytes are refused.
  CHECK(!facile::core::nbt::decode_modified_utf8(bytes_of({0x80})));
  CHECK(!facile::core::nbt::decode_modified_utf8(bytes_of({0xC3})));
}

void test_all_types_roundtrip() {
  Compound c;
  c["b"] = Tag::byte(-5);
  c["s"] = Tag::short_(300);
  c["i"] = Tag::int_(-70000);
  c["l"] = Tag::long_(std::int64_t{1} << 40);
  c["f"] = Tag::float_(1.5F);
  c["d"] = Tag::double_(-2.25);
  c["ba"] = Tag::byte_array({1, 2, 255});
  c["str"] = Tag::string("h\xC3\xA9llo \xF0\x9F\x98\x80");
  c["list"] = Tag::list({Tag::int_(1), Tag::int_(2)});
  c["ia"] = Tag::int_array({1, -2, 3});
  c["la"] = Tag::long_array({1, -2});

  Compound nested;
  nested["x"] = Tag::byte(1);
  c["nested"] = Tag::compound(std::move(nested));

  NamedTag root;
  root.name = "root";
  root.tag = Tag::compound(std::move(c));

  auto encoded = facile::core::nbt::write_named(root, Limits{});
  CHECK(encoded.has_value());
  if (!encoded) return;

  auto decoded = read_file(std::span<const std::uint8_t>(*encoded));
  CHECK(decoded.has_value());
  if (!decoded) return;
  CHECK(decoded->name == "root");
  CHECK(decoded->tag == root.tag);
}

void test_mixed_lists() {
  // A heterogeneous list cannot carry one element type; vanilla writes type 10
  // and wraps each element in a single empty-named member.
  Tag mixed = Tag::list({Tag::int_(1), Tag::string("x"), Tag::byte(7)});
  auto encoded = facile::core::nbt::write_named(NamedTag{"", mixed}, Limits{});
  CHECK(encoded.has_value());
  if (encoded) {
    auto back = read_file(std::span<const std::uint8_t>(*encoded));
    CHECK(back.has_value());
    if (back) CHECK(back->tag == mixed);
    // Root id, empty name length, list element type 10.
    CHECK((*encoded)[3] == 10);
  }

  // A single empty-named compound element would look like a wrapper, so the
  // writer wraps it once more.
  Tag wrapper = Tag::compound(Compound{{"", Tag::int_(5)}});
  Tag wrapped = Tag::list({wrapper, Tag::compound(Compound{{"a", Tag::int_(1)}})});
  auto encoded2 = facile::core::nbt::write_named(NamedTag{"", wrapped}, Limits{});
  CHECK(encoded2.has_value());
  if (encoded2) {
    auto back = read_file(std::span<const std::uint8_t>(*encoded2));
    CHECK(back.has_value());
    if (back) CHECK(back->tag == wrapped);
  }

  // A homogeneous list of compounds keeps element type 10 without wrapping.
  Tag homogenous = Tag::list({Tag::compound(Compound{{"a", Tag::int_(1)}})});
  auto encoded3 = facile::core::nbt::write_named(NamedTag{"", homogenous}, Limits{});
  CHECK(encoded3.has_value());
  if (encoded3) {
    auto back = read_file(std::span<const std::uint8_t>(*encoded3));
    CHECK(back.has_value());
    if (back) CHECK(back->tag == homogenous);
  }
}

void test_nan_and_negative_zero() {
  const float nan_with_payload = std::bit_cast<float>(0x7FC00001u);
  NamedTag root{"", Tag::float_(nan_with_payload)};

  // Disk output canonicalizes a NaN; the network form keeps its bits.
  auto disk = facile::core::nbt::write_named(root, Limits{});
  CHECK(disk.has_value());
  if (disk) {
    const std::uint32_t written = (static_cast<std::uint32_t>((*disk)[3]) << 24) |
                                  (static_cast<std::uint32_t>((*disk)[4]) << 16) |
                                  (static_cast<std::uint32_t>((*disk)[5]) << 8) |
                                  static_cast<std::uint32_t>((*disk)[6]);
    CHECK(written == 0x7FC00000u);
  }

  auto net = facile::core::nbt::write_network(Tag::float_(nan_with_payload), Limits{});
  CHECK(net.has_value());
  if (net) {
    const std::uint32_t written = (static_cast<std::uint32_t>((*net)[1]) << 24) |
                                  (static_cast<std::uint32_t>((*net)[2]) << 16) |
                                  (static_cast<std::uint32_t>((*net)[3]) << 8) |
                                  static_cast<std::uint32_t>((*net)[4]);
    CHECK(written == 0x7FC00001u);
  }

  // Reading normalizes negative zero to positive zero.
  auto neg_zero = read_file(bytes_of({0x05, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00}));
  CHECK(neg_zero.has_value());
  if (neg_zero) {
    CHECK(neg_zero->tag.type() == Type::Float);
    CHECK(std::bit_cast<std::uint32_t>(std::get<float>(neg_zero->tag.value)) == 0u);
  }
}

void test_limits_and_malformed() {
  Compound c;
  c["k"] = Tag::byte(1);
  c["list"] = Tag::list({Tag::int_(1), Tag::int_(2)});
  auto encoded = facile::core::nbt::write_named(NamedTag{"", Tag::compound(std::move(c))}, Limits{});
  CHECK(encoded.has_value());
  if (!encoded) return;

  {
    Error error;
    Limits limits;
    limits.max_bytes = encoded->size() - 1;
    CHECK(!read_file(std::span<const std::uint8_t>(*encoded), limits, &error));
    CHECK(error.reason == "byte limit exceeded");
  }
  {
    Error error;
    Limits limits;
    limits.max_nodes = 1;
    CHECK(!read_file(std::span<const std::uint8_t>(*encoded), limits, &error));
    CHECK(error.reason == "node limit exceeded");
  }

  // Deeply nested compounds are bounded by max_depth.
  Tag deep = Tag::compound();
  for (int i = 0; i < 4; ++i) deep = Tag::compound(Compound{{"c", deep}});
  auto deep_bytes = facile::core::nbt::write_named(NamedTag{"", deep}, Limits{});
  CHECK(deep_bytes.has_value());
  if (deep_bytes) {
    Limits limits;
    limits.max_depth = 2;
    Error error;
    CHECK(!read_file(std::span<const std::uint8_t>(*deep_bytes), limits, &error));
    CHECK(error.reason == "depth limit exceeded");
  }

  // Duplicate keys: Java maps keep the last value.
  auto dup = read_file(bytes_of({0x0A, 0x00, 0x00, 0x01, 0x00, 0x01, 0x6B, 0x01, 0x01, 0x00,
                                 0x01, 0x6B, 0x02, 0x00}));
  CHECK(dup.has_value());
  if (dup) {
    auto* k = dup->tag.get("k");
    CHECK(k && k->type() == Type::Byte && std::get<std::int8_t>(k->value) == 2);
  }

  // A file root's name that is not modified UTF-8 is skipped as empty.
  auto bad_name = read_file(bytes_of({0x0A, 0x00, 0x02, 0xFF, 0xFF, 0x00}));
  CHECK(bad_name.has_value());
  if (bad_name) {
    CHECK(bad_name->name.empty());
    CHECK(bad_name->tag.type() == Type::Compound);
  }

  // Truncated and negative-length inputs are refused.
  CHECK(!read_file(bytes_of({0x0A, 0x00, 0x09, 0xFF})));
  CHECK(!read_file(bytes_of({0x09, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF})));
}

void test_network_has_no_name_field() {
  Compound c;
  c["k"] = Tag::byte(3);
  Tag tag = Tag::compound(std::move(c));

  auto file = facile::core::nbt::write_named(NamedTag{"x", tag}, Limits{});
  auto net = facile::core::nbt::write_network(tag, Limits{});
  CHECK(file.has_value());
  CHECK(net.has_value());
  if (file && net) {
    CHECK(file->size() == net->size() + 3); // name length (2) + "x" (1)
    CHECK((*file)[0] == (*net)[0]);
  }

  auto back = read_net(std::span<const std::uint8_t>(*net));
  CHECK(back.has_value());
  if (back) CHECK(*back == tag);
}

void test_snbt() {
  auto parse = [](std::string_view s) { return facile::core::nbt::parse_snbt(s); };

  auto c1 = parse("{a:1b,}");
  CHECK(c1 && c1->type() == Type::Compound && c1->get("a") != nullptr &&
        c1->get("a")->type() == Type::Byte && std::get<std::int8_t>(c1->get("a")->value) == 1);

  auto l = parse("[1, 2 ,]");
  CHECK(l && l->type() == Type::List && l->as_list() && l->as_list()->size() == 2);

  auto ia = parse("[I;1,2,]");
  CHECK(ia && ia->type() == Type::IntArray);
  if (ia) CHECK((std::get<std::vector<std::int32_t>>(ia->value) ==
                 std::vector<std::int32_t>{1, 2}));

  auto ba = parse("[B;1,2]");
  CHECK(ba && ba->type() == Type::ByteArray);
  if (ba) CHECK((std::get<std::vector<std::uint8_t>>(ba->value) ==
                 std::vector<std::uint8_t>{1, 2}));

  auto la = parse("[L;1,2]");
  CHECK(la && la->type() == Type::LongArray);

  auto quoted = parse("\"hello\"");
  CHECK(quoted && quoted->type() == Type::String &&
        std::get<std::string>(quoted->value) == "hello");

  auto bare = parse("minecraft");
  CHECK(bare && bare->type() == Type::String &&
        std::get<std::string>(bare->value) == "minecraft");

  auto floats = parse("1e5");
  CHECK(floats && floats->type() == Type::Double &&
        std::get<double>(floats->value) == 100000.0);

  auto f32 = parse("1.5f");
  CHECK(f32 && f32->type() == Type::Float && std::get<float>(f32->value) == 1.5F);

  auto b = parse("3b");
  CHECK(b && b->type() == Type::Byte && std::get<std::int8_t>(b->value) == 3);

  auto lg = parse("-2L");
  CHECK(lg && lg->type() == Type::Long && std::get<std::int64_t>(lg->value) == -2);

  auto t = parse("true");
  CHECK(t && t->type() == Type::Byte && std::get<std::int8_t>(t->value) == 1);
  auto f = parse("false");
  CHECK(f && f->type() == Type::Byte && std::get<std::int8_t>(f->value) == 0);

  // Words that look like floats to a lenient parser stay strings.
  auto nan = parse("nan");
  CHECK(nan && nan->type() == Type::String);

  // A compound, list or typed array may end with one trailing comma.
  auto with_comma = parse("{a:[{},],}");
  auto without = parse("{a:[{}]}");
  CHECK(with_comma && without);
  if (with_comma && without) CHECK(*with_comma == *without);

  // `used` reports the bytes consumed.
  std::size_t used = 0;
  auto partial = facile::core::nbt::parse_snbt("123 x", &used);
  CHECK(partial && partial->type() == Type::Int && used == 3);

  // Nesting is bounded at NBT's 512.
  auto nest = [](int depth) {
    std::string s;
    s.reserve(static_cast<std::size_t>(depth) * 2 + 1);
    for (int i = 0; i < depth; ++i) s.push_back('[');
    s.push_back('1');
    for (int i = 0; i < depth; ++i) s.push_back(']');
    return s;
  };
  CHECK(parse(nest(512)).has_value());
  CHECK(!parse(nest(513)).has_value());
}

void test_compare_nbt() {
  using facile::core::nbt::compare_nbt;

  Compound expected;
  expected["a"] = Tag::int_(1);
  Compound bigger;
  bigger["a"] = Tag::int_(1);
  bigger["b"] = Tag::int_(2);
  Tag expected_tag = Tag::compound(expected);
  Tag bigger_tag = Tag::compound(bigger);
  CHECK(compare_nbt(expected_tag, &bigger_tag));

  Compound wrong;
  wrong["a"] = Tag::int_(2);
  Tag wrong_tag = Tag::compound(wrong);
  CHECK(!compare_nbt(expected_tag, &wrong_tag));

  // Lists compare as multisets: every expected element must appear.
  Tag want = Tag::list({Tag::int_(1), Tag::int_(2)});
  Tag have = Tag::list({Tag::int_(3), Tag::int_(2), Tag::int_(1)});
  CHECK(compare_nbt(want, &have));

  Tag extra = Tag::list({Tag::int_(1)});
  Tag empty_list = Tag::list();
  CHECK(!compare_nbt(extra, &empty_list));

  CHECK(!compare_nbt(Tag::int_(1), nullptr));
}

} // namespace

int main() {
  test_modified_utf8();
  test_all_types_roundtrip();
  test_mixed_lists();
  test_nan_and_negative_zero();
  test_limits_and_malformed();
  test_network_has_no_name_field();
  test_snbt();
  test_compare_nbt();

  if (failures != 0) {
    std::cerr << failures << " failure(s)\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
