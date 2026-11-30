#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "facile/core/java_string.hpp"
#include "facile/core/nbt.hpp"

namespace facile::protocol {

// Guava Hashing.crc32c(): CRC-32C (Castagnoli) of the bytes.
[[nodiscard]] inline std::uint32_t crc32c(std::span<const std::uint8_t> bytes) {
  static constexpr auto kTable = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t crc = i;
      for (int bit = 0; bit < 8; ++bit) {
        crc = (crc & 1u) ? ((crc >> 1) ^ 0x82F63B78u) : (crc >> 1);
      }
      table[i] = crc;
    }
    return table;
  }();
  std::uint32_t crc = 0xFFFFFFFFu;
  for (std::uint8_t b : bytes) crc = kTable[(crc ^ b) & 0xFFu] ^ (crc >> 8);
  return ~crc;
}

[[nodiscard]] inline std::uint32_t crc32c(std::string_view bytes) {
  return crc32c(std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
}

// A Guava HashCode of CRC32C (four-byte IntHashCode).
struct HashCode {
  std::uint32_t value;

  constexpr explicit HashCode(std::uint32_t v) noexcept : value(v) {}

  // HashCode.asInt: what HashedPatchMap sends for a component.
  [[nodiscard]] constexpr std::int32_t as_int() const noexcept {
    return std::bit_cast<std::int32_t>(value);
  }
  // HashCode.asBytes: little-endian, as IntHashCode stores it.
  [[nodiscard]] constexpr std::array<std::uint8_t, 4> as_bytes() const noexcept {
    return {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)};
  }

  friend constexpr bool operator==(const HashCode&, const HashCode&) = default;
};

namespace detail {

// Guava's Hasher for CRC32C: a byte buffer, hashed once at the end.
struct Hasher {
  std::vector<std::uint8_t> bytes;

  Hasher& byte(std::uint8_t v) {
    bytes.push_back(v);
    return *this;
  }
  Hasher& append(std::span<const std::uint8_t> v) {
    bytes.insert(bytes.end(), v.begin(), v.end());
    return *this;
  }
  // Rust's to_le_bytes() on an integer of any width.
  template <class T>
  Hasher& le(T v) {
    static_assert(std::is_integral_v<T>);
    using U = std::make_unsigned_t<T>;
    const U bits = std::bit_cast<U>(v);
    for (std::size_t i = 0; i < sizeof(T); ++i) {
      bytes.push_back(static_cast<std::uint8_t>((bits >> (i * 8)) & 0xFFu));
    }
    return *this;
  }
  [[nodiscard]] HashCode hash() const { return HashCode{crc32c(bytes)}; }
};

// Tag::type() lives in nbt.cpp; derive it from the variant index to stay header-only.
[[nodiscard]] inline core::nbt::Type tag_type(const core::nbt::Tag& tag) {
  switch (tag.value.index()) {
  case 0: return core::nbt::Type::End;
  case 1: return core::nbt::Type::Byte;
  case 2: return core::nbt::Type::Short;
  case 3: return core::nbt::Type::Int;
  case 4: return core::nbt::Type::Long;
  case 5: return core::nbt::Type::Float;
  case 6: return core::nbt::Type::Double;
  case 7: return core::nbt::Type::ByteArray;
  case 8: return core::nbt::Type::String;
  case 9: return core::nbt::Type::List;
  case 10: return core::nbt::Type::Compound;
  case 11: return core::nbt::Type::IntArray;
  case 12: return core::nbt::Type::LongArray;
  default: return core::nbt::Type::End;
  }
}

} // namespace detail

// HashOps.CRC32C_INSTANCE: the create* methods and NbtOps.convertTo.
struct HashOps {
  // HashOps.empty: the hash of the payload [TAG_EMPTY].
  [[nodiscard]] static HashCode empty() {
    detail::Hasher h;
    h.byte(1);
    return h.hash();
  }
  [[nodiscard]] static HashCode empty_map() {
    detail::Hasher h;
    h.byte(2).byte(3);
    return h.hash();
  }
  [[nodiscard]] static HashCode empty_list() {
    detail::Hasher h;
    h.byte(4).byte(5);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_byte(std::int8_t v) {
    detail::Hasher h;
    h.byte(6).byte(static_cast<std::uint8_t>(v));
    return h.hash();
  }
  [[nodiscard]] static HashCode create_short(std::int16_t v) {
    detail::Hasher h;
    h.byte(7).le(v);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_int(std::int32_t v) {
    detail::Hasher h;
    h.byte(8).le(v);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_long(std::int64_t v) {
    detail::Hasher h;
    h.byte(9).le(v);
    return h.hash();
  }
  // From the raw bits: putFloat writes floatToRawIntBits.
  [[nodiscard]] static HashCode create_float(std::uint32_t bits) {
    detail::Hasher h;
    h.byte(10).le(bits);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_double(std::uint64_t bits) {
    detail::Hasher h;
    h.byte(11).le(bits);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_f32(float v) {
    return create_float(std::bit_cast<std::uint32_t>(v));
  }
  [[nodiscard]] static HashCode create_f64(double v) {
    return create_double(std::bit_cast<std::uint64_t>(v));
  }
  // createString: the UTF-16 length, then each unit (putUnencodedChars).
  [[nodiscard]] static HashCode create_string_units(std::span<const std::uint16_t> units) {
    detail::Hasher h;
    h.byte(12).le(static_cast<std::int32_t>(units.size()));
    for (std::uint16_t u : units) h.le(u);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_string_units(std::initializer_list<std::uint16_t> units) {
    return create_string_units(std::span<const std::uint16_t>(units.begin(), units.size()));
  }
  [[nodiscard]] static HashCode create_string(std::string_view v) {
    return create_string_units(core::JavaString::from_utf8(v).units);
  }
  [[nodiscard]] static HashCode create_boolean(bool v) {
    detail::Hasher h;
    h.byte(13).byte(v ? 1 : 0);
    return h.hash();
  }

  // createMap: entries sorted by key hash, then value hash (both unsigned).
  [[nodiscard]] static HashCode create_map(std::vector<std::pair<HashCode, HashCode>> entries) {
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
      return std::pair{a.first.value, a.second.value} < std::pair{b.first.value, b.second.value};
    });
    detail::Hasher h;
    h.byte(2);
    for (const auto& [k, v] : entries) h.append(k.as_bytes()).append(v.as_bytes());
    h.byte(3);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_map(std::initializer_list<std::pair<HashCode, HashCode>> entries) {
    return create_map(std::vector<std::pair<HashCode, HashCode>>(entries.begin(), entries.end()));
  }

  // createList: values in order; each is padded to a long by as_bytes().
  [[nodiscard]] static HashCode create_list(std::span<const HashCode> values) {
    detail::Hasher h;
    h.byte(4);
    for (const HashCode& v : values) h.append(v.as_bytes());
    h.byte(5);
    return h.hash();
  }
  template <class Range>
  [[nodiscard]] static HashCode create_list(const Range& values) {
    detail::Hasher h;
    h.byte(4);
    for (const HashCode& v : values) h.append(v.as_bytes());
    h.byte(5);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_list(std::initializer_list<HashCode> values) {
    return create_list(std::span<const HashCode>(values.begin(), values.size()));
  }

  [[nodiscard]] static HashCode create_byte_list(std::span<const std::uint8_t> values) {
    detail::Hasher h;
    h.byte(14).append(values).byte(15);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_byte_list(std::initializer_list<std::uint8_t> values) {
    return create_byte_list(std::span<const std::uint8_t>(values.begin(), values.size()));
  }
  [[nodiscard]] static HashCode create_int_list(std::span<const std::int32_t> values) {
    detail::Hasher h;
    h.byte(16);
    for (std::int32_t v : values) h.le(v);
    h.byte(17);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_int_list(std::initializer_list<std::int32_t> values) {
    return create_int_list(std::span<const std::int32_t>(values.begin(), values.size()));
  }
  [[nodiscard]] static HashCode create_long_list(std::span<const std::int64_t> values) {
    detail::Hasher h;
    h.byte(18);
    for (std::int64_t v : values) h.le(v);
    h.byte(19);
    return h.hash();
  }
  [[nodiscard]] static HashCode create_long_list(std::initializer_list<std::int64_t> values) {
    return create_long_list(std::span<const std::int64_t>(values.begin(), values.size()));
  }

  // NbtOps.convertTo(HashOps, tag): how CompoundTag.CODEC (custom_data) is hashed.
  // bool_keys names compound keys whose byte value Codec.BOOL turns into a boolean.
  [[nodiscard]] static HashCode from_nbt(const core::nbt::Tag& tag,
                                         std::span<const std::string_view> bool_keys = {}) {
    using core::nbt::Type;
    switch (detail::tag_type(tag)) {
    case Type::End: return empty();
    case Type::Byte: return create_byte(std::get<std::int8_t>(tag.value));
    case Type::Short: return create_short(std::get<std::int16_t>(tag.value));
    case Type::Int: return create_int(std::get<std::int32_t>(tag.value));
    case Type::Long: return create_long(std::get<std::int64_t>(tag.value));
    case Type::Float: return create_float(std::bit_cast<std::uint32_t>(std::get<float>(tag.value)));
    case Type::Double: return create_double(std::bit_cast<std::uint64_t>(std::get<double>(tag.value)));
    case Type::ByteArray: return create_byte_list(std::get<std::vector<std::uint8_t>>(tag.value));
    case Type::String:
      return create_string_units(core::JavaString::from_utf8(std::get<std::string>(tag.value)).units);
    case Type::List: {
      const auto& items = *std::get<std::shared_ptr<core::nbt::List>>(tag.value);
      std::vector<HashCode> hashes;
      hashes.reserve(items.size());
      for (const auto& item : items) hashes.push_back(from_nbt(item, bool_keys));
      return create_list(hashes);
    }
    case Type::Compound: {
      const auto& map = *std::get<std::shared_ptr<core::nbt::Compound>>(tag.value);
      std::vector<std::pair<HashCode, HashCode>> entries;
      entries.reserve(map.size());
      for (const auto& [key, value] : map) {
        // JavaString units, not UTF-8 bytes: JavaString equality is by UTF-16 units.
        const auto units = core::JavaString::from_utf8(key).units;
        std::optional<HashCode> as_bool;
        if (detail::tag_type(value) == Type::Byte) {
          for (std::string_view name : bool_keys) {
            if (core::JavaString::from_utf8(name).units == units) {
              as_bool = create_boolean(std::get<std::int8_t>(value.value) != 0);
              break;
            }
          }
        }
        entries.emplace_back(create_string_units(units), as_bool ? *as_bool : from_nbt(value, bool_keys));
      }
      return create_map(std::move(entries));
    }
    case Type::IntArray: return create_int_list(std::get<std::vector<std::int32_t>>(tag.value));
    case Type::LongArray: return create_long_list(std::get<std::vector<std::int64_t>>(tag.value));
    }
    return empty(); // Type::End, kept for exhaustiveness.
  }
  [[nodiscard]] static HashCode from_nbt(const core::nbt::Tag& tag,
                                         std::initializer_list<std::string_view> bool_keys) {
    return from_nbt(tag, std::span<const std::string_view>(bool_keys.begin(), bool_keys.size()));
  }
};

// HashOps.MapHashBuilder: a record codec's fields, hashed as a map. Rust's
// consuming builder is expressed here as a mutating fluent builder.
class RecordHash {
public:
  // Rust RecordHash::new(); `new` is a keyword in C++.
  [[nodiscard]] static RecordHash make() { return RecordHash{}; }

  RecordHash& field(std::string_view name, HashCode value) {
    entries_.emplace_back(HashOps::create_string(name), value);
    return *this;
  }
  RecordHash& optional(std::string_view name, std::optional<HashCode> value) {
    if (value) field(name, *value); // optionalFieldOf leaves absent fields out.
    return *this;
  }
  [[nodiscard]] HashCode build() const { return HashOps::create_map(entries_); }

private:
  std::vector<std::pair<HashCode, HashCode>> entries_;
};

} // namespace facile::protocol
