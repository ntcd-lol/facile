#pragma once

// Ported subset of crates/horizon-protocol/src/buf.rs: packet byte cursors,
// fixed-width primitives, VarInt/VarLong (plus conventional zigzag helpers),
// bounded read/write helpers and the StreamCodec-style tags. NBT I/O and the
// packet! macro are out of scope here (they need the NBT Tag type / Rust macros).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace facile::protocol {

// Mirrors horizon_protocol::Error for a malformed or unsupported packet body.
class BufferError : public std::runtime_error {
public:
  explicit BufferError(const std::string& message) : std::runtime_error(message) {}
};

inline constexpr std::size_t kNbtQuota = 2'097'152;
inline constexpr std::size_t kNbtMaxTags = kNbtQuota / 8;

namespace detail {

inline void append_bytes(std::string& out, std::span<const std::uint8_t> bytes) {
  if (!bytes.empty()) {
    out.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  }
}

template <typename U>
[[nodiscard]] U read_be(std::span<const std::uint8_t> bytes) {
  U value = 0;
  for (std::uint8_t byte : bytes) {
    value = static_cast<U>(static_cast<U>(value << 8) | static_cast<U>(byte));
  }
  return value;
}

// std::str::from_utf8's first error: maximal subpart grouping, with a missing
// error_len meaning "truncated at the end of the input".
struct Utf8Error {
  std::size_t valid_up_to;
  std::optional<std::size_t> error_len;
};

[[nodiscard]] inline Utf8Error utf8_error(std::span<const std::uint8_t> bytes) noexcept {
  std::size_t i = 0;
  while (i < bytes.size()) {
    const std::uint8_t lead = bytes[i];
    if (lead < 0x80) {
      ++i;
      continue;
    }
    std::size_t need = 0;
    std::uint8_t low = 0x80;
    std::uint8_t high = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) need = 1;
    else if (lead == 0xE0) { need = 2; low = 0xA0; }
    else if (lead >= 0xE1 && lead <= 0xEC) need = 2;
    else if (lead == 0xED) { need = 2; high = 0x9F; }
    else if (lead >= 0xEE && lead <= 0xEF) need = 2;
    else if (lead == 0xF0) { need = 3; low = 0x90; }
    else if (lead >= 0xF1 && lead <= 0xF3) need = 3;
    else if (lead == 0xF4) { need = 3; high = 0x8F; }
    else return {i, 1};

    auto truncated = [&](std::size_t consumed) -> Utf8Error {
      if (i + consumed >= bytes.size()) return {i, std::nullopt};
      return {i, consumed};
    };
    if (i + 1 >= bytes.size()) return truncated(1);
    if (bytes[i + 1] < low || bytes[i + 1] > high) return {i, 1};
    for (std::size_t k = 2; k <= need; ++k) {
      if (i + k >= bytes.size()) return truncated(k);
      if ((bytes[i + k] & 0xC0) != 0x80) return {i, k};
    }
    i += need + 1;
  }
  return {bytes.size(), std::nullopt};
}

// Java's Utf8String.read: an encoded surrogate (even a truncated prefix) is
// consumed as one U+FFFD, unlike Rust's default lossy decoder.
[[nodiscard]] inline std::string packet_utf8(std::span<const std::uint8_t> bytes) {
  std::string out;
  for (;;) {
    const Utf8Error err = utf8_error(bytes);
    if (err.valid_up_to == bytes.size()) {
      append_bytes(out, bytes);
      return out;
    }
    append_bytes(out, bytes.subspan(0, err.valid_up_to));
    const auto rest = bytes.subspan(err.valid_up_to);
    std::size_t consumed;
    if (rest.size() >= 2 && rest[0] == 0xED && rest[1] >= 0xA0 && rest[1] <= 0xBF) {
      consumed = (rest.size() >= 3 && (rest[2] & 0xC0) == 0x80) ? 3 : 2;
    } else {
      consumed = err.error_len.value_or(rest.size());
    }
    out.append("\xEF\xBF\xBD");
    bytes = rest.subspan(std::min(consumed, rest.size()));
  }
}

// Java String.length(): UTF-16 code units, so a non-BMP scalar counts twice.
[[nodiscard]] inline std::size_t utf16_units(std::string_view s) noexcept {
  std::size_t units = 0;
  for (std::size_t i = 0; i < s.size();) {
    const auto lead = static_cast<unsigned char>(s[i]);
    std::uint32_t cp;
    std::size_t len;
    if (lead < 0x80) { cp = lead; len = 1; }
    else if ((lead & 0xE0) == 0xC0) { cp = lead & 0x1F; len = 2; }
    else if ((lead & 0xF0) == 0xE0) { cp = lead & 0x0F; len = 3; }
    else { cp = lead & 0x07; len = 4; }
    for (std::size_t k = 1; k < len && i + k < s.size(); ++k) {
      cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    }
    units += cp >= 0x10000 ? 2 : 1;
    i += len;
  }
  return units;
}

[[nodiscard]] constexpr std::int32_t sign_extend(std::uint64_t bits, int width) noexcept {
  const std::uint64_t mask = (std::uint64_t{1} << width) - 1;
  const std::uint64_t value = bits & mask;
  const std::uint64_t sign = std::uint64_t{1} << (width - 1);
  if ((value & sign) != 0) {
    return static_cast<std::int32_t>(value) - static_cast<std::int32_t>(sign << 1);
  }
  return static_cast<std::int32_t>(value);
}

[[nodiscard]] constexpr std::uint32_t zigzag_encode32(std::int32_t v) noexcept {
  const auto u = static_cast<std::uint32_t>(v);
  return (u << 1) ^ static_cast<std::uint32_t>(v < 0 ? -1 : 0);
}

[[nodiscard]] constexpr std::int32_t zigzag_decode32(std::uint32_t z) noexcept {
  return static_cast<std::int32_t>(z >> 1) ^ -static_cast<std::int32_t>(z & 1u);
}

[[nodiscard]] constexpr std::uint64_t zigzag_encode64(std::int64_t v) noexcept {
  const auto u = static_cast<std::uint64_t>(v);
  return (u << 1) ^ static_cast<std::uint64_t>(v < 0 ? -1 : 0);
}

[[nodiscard]] constexpr std::int64_t zigzag_decode64(std::uint64_t z) noexcept {
  return static_cast<std::int64_t>(z >> 1) ^ -static_cast<std::int64_t>(z & 1u);
}

// Rust's `as u64` saturates; C++ casts of out-of-range floats do not.
[[nodiscard]] inline std::uint64_t saturating_u64(double v) noexcept {
  if (std::isnan(v) || v <= 0.0) return 0;
  if (v >= 18446744073709551616.0) return std::numeric_limits<std::uint64_t>::max();
  return static_cast<std::uint64_t>(v);
}

} // namespace detail

inline void write_varint(std::vector<std::uint8_t>& out, std::int32_t v) {
  auto value = static_cast<std::uint32_t>(v);
  for (;;) {
    if ((value & ~std::uint32_t{0x7F}) == 0) {
      out.push_back(static_cast<std::uint8_t>(value));
      return;
    }
    out.push_back(static_cast<std::uint8_t>(value & 0x7Fu) | 0x80u);
    value >>= 7;
  }
}

inline void write_varlong(std::vector<std::uint8_t>& out, std::int64_t v) {
  auto value = static_cast<std::uint64_t>(v);
  for (;;) {
    if ((value & ~std::uint64_t{0x7F}) == 0) {
      out.push_back(static_cast<std::uint8_t>(value));
      return;
    }
    out.push_back(static_cast<std::uint8_t>(value & 0x7Fu) | 0x80u);
    value >>= 7;
  }
}

[[nodiscard]] inline std::size_t varint_size(std::int32_t v) noexcept {
  const auto value = static_cast<std::uint32_t>(v);
  for (std::size_t i = 1; i < 5; ++i) {
    if ((value >> (7 * i)) == 0) return i;
  }
  return 5;
}

using UuidBytes = std::array<std::uint8_t, 16>;

/// A cursor over a received packet body.
class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> data) : data_(data) {}
  Reader(const std::vector<std::uint8_t>& data) : data_(data) {}
  Reader(const UuidBytes& data) : data_(data) {}

  [[nodiscard]] std::size_t remaining() const noexcept { return data_.size() - pos_; }
  [[nodiscard]] std::size_t position() const noexcept { return pos_; }

  // Bytes read since an earlier position(); an out-of-range start is clamped.
  [[nodiscard]] std::span<const std::uint8_t> since(std::size_t start) const noexcept {
    const std::size_t from = std::min(start, pos_);
    return data_.subspan(from, pos_ - from);
  }

  std::span<const std::uint8_t> rest() noexcept {
    const auto out = data_.subspan(pos_);
    pos_ = data_.size();
    return out;
  }

  std::span<const std::uint8_t> bytes(std::size_t n) {
    if (remaining() < n) {
      throw BufferError("needed " + std::to_string(n) + " bytes, " +
                        std::to_string(remaining()) + " left");
    }
    const auto out = data_.subspan(pos_, n);
    pos_ += n;
    return out;
  }

  std::uint8_t u8() { return bytes(1)[0]; }
  std::int8_t i8() { return std::bit_cast<std::int8_t>(u8()); }
  bool bool_() { return u8() != 0; }
  std::int16_t i16() { return std::bit_cast<std::int16_t>(detail::read_be<std::uint16_t>(bytes(2))); }
  std::uint16_t u16() { return detail::read_be<std::uint16_t>(bytes(2)); }
  std::int32_t i32() { return std::bit_cast<std::int32_t>(detail::read_be<std::uint32_t>(bytes(4))); }
  std::uint32_t u32() { return detail::read_be<std::uint32_t>(bytes(4)); }
  std::int64_t i64() { return std::bit_cast<std::int64_t>(detail::read_be<std::uint64_t>(bytes(8))); }
  float f32() { return std::bit_cast<float>(u32()); }
  double f64() { return std::bit_cast<double>(detail::read_be<std::uint64_t>(bytes(8))); }

  // VarInt.read: at most five 7-bit groups, least significant first.
  std::int32_t varint() {
    const std::uint8_t first = next_byte();
    if ((first & 0x80u) == 0) return static_cast<std::int32_t>(first);
    std::uint32_t value = first & 0x7Fu;
    for (int i = 1; i < 5; ++i) {
      const std::uint8_t byte = next_byte();
      value |= static_cast<std::uint32_t>(byte & 0x7Fu) << (7 * i);
      if ((byte & 0x80u) == 0) return std::bit_cast<std::int32_t>(value);
    }
    throw BufferError("VarInt too big");
  }

  // VarLong.read: at most ten 7-bit groups.
  std::int64_t varlong() {
    const std::uint8_t first = next_byte();
    if ((first & 0x80u) == 0) return static_cast<std::int64_t>(first);
    std::uint64_t value = first & 0x7Fu;
    for (int i = 1; i < 10; ++i) {
      const std::uint8_t byte = next_byte();
      value |= static_cast<std::uint64_t>(byte & 0x7Fu) << (7 * i);
      if ((byte & 0x80u) == 0) return std::bit_cast<std::int64_t>(value);
    }
    throw BufferError("VarLong too big");
  }

  // The unsigned zigzag mapping, carried over the same varint/varlong wire form.
  std::int32_t zigzag_varint() { return detail::zigzag_decode32(static_cast<std::uint32_t>(varint())); }
  std::int64_t zigzag_varlong() { return detail::zigzag_decode64(static_cast<std::uint64_t>(varlong())); }

  // ByteBufCodecs.readCount: a VarInt count bounded by `max`.
  std::size_t count(std::size_t max) {
    const std::int32_t n = varint();
    if (n < 0) throw BufferError("negative count " + std::to_string(n));
    const auto value = static_cast<std::size_t>(n);
    if (value > max) {
      throw BufferError(std::to_string(value) + " elements is more than allowed " +
                        std::to_string(max));
    }
    return value;
  }

  // Utf8String.read: VarInt byte length, Java replacement decoding, at most
  // `max` UTF-16 code units.
  std::string string(std::size_t max) {
    const std::size_t max_bytes = max > std::numeric_limits<std::size_t>::max() / 3
                                      ? std::numeric_limits<std::size_t>::max()
                                      : max * 3;
    const std::size_t len = count(max_bytes);
    std::string value = detail::packet_utf8(bytes(len));
    if (detail::utf16_units(value) > max) {
      throw BufferError("string longer than " + std::to_string(max) + " chars");
    }
    return value;
  }

  std::vector<std::uint8_t> byte_array(std::size_t max) {
    const auto span = bytes(count(max));
    return {span.begin(), span.end()};
  }

  UuidBytes uuid() {
    UuidBytes out{};
    const auto span = bytes(16);
    std::copy(span.begin(), span.end(), out.begin());
    return out;
  }

  std::vector<std::int64_t> long_array() {
    std::vector<std::int64_t> out;
    const std::size_t n = count(remaining() / 8);
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) out.push_back(i64());
    return out;
  }

  std::vector<std::int64_t> fixed_longs(std::size_t n) {
    if (n > remaining() / 8) throw BufferError("fixed long array past the end");
    std::vector<std::int64_t> out;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) out.push_back(i64());
    return out;
  }

private:
  std::uint8_t next_byte() {
    if (pos_ >= data_.size()) {
      throw BufferError("needed 1 bytes, " + std::to_string(remaining()) + " left");
    }
    return data_[pos_++];
  }

  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
};

/// An outgoing packet body.
class Writer {
public:
  std::vector<std::uint8_t> data;

  Writer() = default;
  explicit Writer(std::vector<std::uint8_t> bytes) : data(std::move(bytes)) {}

  void u8(std::uint8_t v) { data.push_back(v); }
  void i8(std::int8_t v) { data.push_back(static_cast<std::uint8_t>(v)); }
  void bool_(bool v) { data.push_back(v ? 1u : 0u); }
  void i16(std::int16_t v) { write_be(std::bit_cast<std::uint16_t>(v)); }
  void u16(std::uint16_t v) { write_be(v); }
  void i32(std::int32_t v) { write_be(std::bit_cast<std::uint32_t>(v)); }
  void u32(std::uint32_t v) { write_be(v); }
  void i64(std::int64_t v) { write_be(std::bit_cast<std::uint64_t>(v)); }
  void f32(float v) { write_be(std::bit_cast<std::uint32_t>(v)); }
  void f64(double v) { write_be(std::bit_cast<std::uint64_t>(v)); }

  void varint(std::int32_t v) { write_varint(data, v); }
  void varlong(std::int64_t v) { write_varlong(data, v); }

  void zigzag_varint(std::int32_t v) {
    write_varint(data, std::bit_cast<std::int32_t>(detail::zigzag_encode32(v)));
  }
  void zigzag_varlong(std::int64_t v) {
    write_varlong(data, std::bit_cast<std::int64_t>(detail::zigzag_encode64(v)));
  }

  void string(std::string_view s) {
    varint(static_cast<std::int32_t>(s.size()));
    data.insert(data.end(), s.begin(), s.end());
  }

  void byte_array(std::span<const std::uint8_t> bytes) {
    varint(static_cast<std::int32_t>(bytes.size()));
    data.insert(data.end(), bytes.begin(), bytes.end());
  }

  void bytes(std::span<const std::uint8_t> bytes) {
    data.insert(data.end(), bytes.begin(), bytes.end());
  }

  void uuid(const UuidBytes& v) { bytes(v); }

  void long_array(std::span<const std::int64_t> v) {
    varint(static_cast<std::int32_t>(v.size()));
    for (std::int64_t value : v) i64(value);
  }

private:
  template <typename U>
  void write_be(U value) {
    for (std::size_t i = sizeof(U); i-- > 0;) {
      data.push_back(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
    }
  }
};

// StreamCodec-style tags (Rust's Codec<T> implementations).
struct Bool { using value_type = bool;
  static value_type read(Reader& r) { return r.bool_(); }
  static void write(const value_type& v, Writer& w) { w.bool_(v); } };
struct Byte { using value_type = std::int8_t;
  static value_type read(Reader& r) { return r.i8(); }
  static void write(const value_type& v, Writer& w) { w.i8(v); } };
struct UByte { using value_type = std::uint8_t;
  static value_type read(Reader& r) { return r.u8(); }
  static void write(const value_type& v, Writer& w) { w.u8(v); } };
struct Short { using value_type = std::int16_t;
  static value_type read(Reader& r) { return r.i16(); }
  static void write(const value_type& v, Writer& w) { w.i16(v); } };
struct UShort { using value_type = std::uint16_t;
  static value_type read(Reader& r) { return r.u16(); }
  static void write(const value_type& v, Writer& w) { w.u16(v); } };
struct Int { using value_type = std::int32_t;
  static value_type read(Reader& r) { return r.i32(); }
  static void write(const value_type& v, Writer& w) { w.i32(v); } };
struct Long { using value_type = std::int64_t;
  static value_type read(Reader& r) { return r.i64(); }
  static void write(const value_type& v, Writer& w) { w.i64(v); } };
struct Float { using value_type = float;
  static value_type read(Reader& r) { return r.f32(); }
  static void write(const value_type& v, Writer& w) { w.f32(v); } };
struct Double { using value_type = double;
  static value_type read(Reader& r) { return r.f64(); }
  static void write(const value_type& v, Writer& w) { w.f64(v); } };
struct VarInt { using value_type = std::int32_t;
  static value_type read(Reader& r) { return r.varint(); }
  static void write(const value_type& v, Writer& w) { w.varint(v); } };
struct VarLong { using value_type = std::int64_t;
  static value_type read(Reader& r) { return r.varlong(); }
  static void write(const value_type& v, Writer& w) { w.varlong(v); } };
struct Uuid { using value_type = UuidBytes;
  static value_type read(Reader& r) { return r.uuid(); }
  static void write(const value_type& v, Writer& w) { w.uuid(v); } };

// ByteBufCodecs.STRING_UTF8 (32767 chars).
struct Str { using value_type = std::string;
  static value_type read(Reader& r) { return r.string(32767); }
  static void write(const value_type& v, Writer& w) { w.string(v); } };

template <std::size_t N>
struct StrN { using value_type = std::string;
  static value_type read(Reader& r) { return r.string(N); }
  static void write(const value_type& v, Writer& w) { w.string(v); } };

// Identifier.STREAM_CODEC: validate and qualify with the default namespace.
struct Ident { using value_type = std::string;
  static value_type read(Reader& r) {
    const std::string value = r.string(32767);
    const std::size_t colon = value.find(':');
    const bool has_colon = colon != std::string::npos;
    const bool qualified = has_colon && colon > 0;
    const std::string_view raw_namespace = has_colon ? std::string_view(value).substr(0, colon)
                                                     : std::string_view{};
    const std::string_view namespace_ = raw_namespace.empty() ? std::string_view("minecraft")
                                                             : raw_namespace;
    const std::string_view path = has_colon ? std::string_view(value).substr(colon + 1)
                                            : std::string_view(value);
    const auto ns_ok = [](unsigned char c) {
      return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    };
    const auto path_ok = [&](unsigned char c) { return ns_ok(c) || c == '/'; };
    for (unsigned char c : namespace_) if (!ns_ok(c)) throw BufferError("invalid resource identifier");
    for (unsigned char c : path) if (!path_ok(c)) throw BufferError("invalid resource identifier");
    if (qualified) return value;
    return std::string(namespace_) + ":" + std::string(path);
  }
  static void write(const value_type& v, Writer& w) { w.string(v); } };

struct Bytes { using value_type = std::vector<std::uint8_t>;
  static value_type read(Reader& r) { return r.byte_array(r.remaining()); }
  static void write(const value_type& v, Writer& w) { w.byte_array(v); } };

template <std::size_t N>
struct BytesN { using value_type = std::vector<std::uint8_t>;
  static value_type read(Reader& r) { return r.byte_array(N); }
  static void write(const value_type& v, Writer& w) { w.byte_array(v); } };

struct Rest { using value_type = std::vector<std::uint8_t>;
  static value_type read(Reader& r) {
    const auto span = r.rest();
    return {span.begin(), span.end()};
  }
  static void write(const value_type& v, Writer& w) { w.bytes(v); } };

template <std::size_t N>
struct RestN { using value_type = std::vector<std::uint8_t>;
  static value_type read(Reader& r) {
    if (r.remaining() > N) {
      throw BufferError("Payload may not be larger than " + std::to_string(N) + " bytes");
    }
    const auto span = r.rest();
    return {span.begin(), span.end()};
  }
  static void write(const value_type& v, Writer& w) { w.bytes(v); } };

struct Longs { using value_type = std::vector<std::int64_t>;
  static value_type read(Reader& r) { return r.long_array(); }
  static void write(const value_type& v, Writer& w) { w.long_array(v); } };

template <typename C>
struct List { using value_type = std::vector<typename C::value_type>;
  static value_type read(Reader& r) {
    value_type out;
    const std::size_t n = r.count(r.remaining());
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) out.push_back(C::read(r));
    return out;
  }
  static void write(const value_type& v, Writer& w) {
    w.varint(static_cast<std::int32_t>(v.size()));
    for (const auto& element : v) C::write(element, w);
  } };

template <typename C>
struct Opt { using value_type = std::optional<typename C::value_type>;
  static value_type read(Reader& r) {
    if (r.bool_()) return C::read(r);
    return std::nullopt;
  }
  static void write(const value_type& v, Writer& w) {
    w.bool_(v.has_value());
    if (v) C::write(*v, w);
  } };

// ByteBufCodecs.OPTIONAL_VAR_INT: 0 = empty, otherwise value + 1.
struct OptVarInt { using value_type = std::optional<std::int32_t>;
  static value_type read(Reader& r) {
    const std::int32_t v = r.varint();
    if (v == 0) return std::nullopt;
    return v - 1;
  }
  static void write(const value_type& v, Writer& w) {
    w.varint(v ? std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(*v) + 1u) : 0);
  } };

struct VarVec3i { using value_type = std::array<std::int32_t, 3>;
  static value_type read(Reader& r) { return {r.varint(), r.varint(), r.varint()}; }
  static void write(const value_type& v, Writer& w) {
    for (std::int32_t n : v) w.varint(n);
  } };

struct Vec3d { using value_type = std::array<double, 3>;
  static value_type read(Reader& r) { return {r.f64(), r.f64(), r.f64()}; }
  static void write(const value_type& v, Writer& w) {
    for (double c : v) w.f64(c);
  } };

// BlockPos.STREAM_CODEC: x (26 bits), z (26 bits), y (12 bits) in one long.
[[nodiscard]] inline std::int64_t pack_block_pos(std::array<std::int32_t, 3> p) noexcept {
  const auto x = static_cast<std::uint64_t>(static_cast<std::int64_t>(p[0])) & 0x3FFFFFFULL;
  const auto z = static_cast<std::uint64_t>(static_cast<std::int64_t>(p[2])) & 0x3FFFFFFULL;
  const auto y = static_cast<std::uint64_t>(static_cast<std::int64_t>(p[1])) & 0xFFFULL;
  return std::bit_cast<std::int64_t>((x << 38) | (z << 12) | y);
}

[[nodiscard]] inline std::array<std::int32_t, 3> unpack_block_pos(std::int64_t v) noexcept {
  const auto bits = static_cast<std::uint64_t>(v);
  return {detail::sign_extend(bits >> 38, 26), detail::sign_extend(bits, 12),
          detail::sign_extend(bits >> 12, 26)};
}

struct Pos { using value_type = std::array<std::int32_t, 3>;
  static value_type read(Reader& r) { return unpack_block_pos(r.i64()); }
  static void write(const value_type& v, Writer& w) { w.i64(pack_block_pos(v)); } };

// ChunkPos: x in the low and z in the high 32 bits.
struct ChunkPos { using value_type = std::array<std::int32_t, 2>;
  static value_type read(Reader& r) {
    const auto v = static_cast<std::uint64_t>(r.i64());
    return {std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(v)),
            std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(v >> 32))};
  }
  static void write(const value_type& v, Writer& w) {
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(v[0]));
    const auto z = static_cast<std::uint64_t>(static_cast<std::uint32_t>(v[1]));
    w.i64(std::bit_cast<std::int64_t>(x | (z << 32)));
  } };

// SectionPos: x (22 bits), z (22 bits), y (20 bits).
[[nodiscard]] inline std::int64_t pack_section_pos(std::array<std::int32_t, 3> v) noexcept {
  const auto x = static_cast<std::uint64_t>(static_cast<std::int64_t>(v[0])) & 0x3FFFFFULL;
  const auto z = static_cast<std::uint64_t>(static_cast<std::int64_t>(v[2])) & 0x3FFFFFULL;
  const auto y = static_cast<std::uint64_t>(static_cast<std::int64_t>(v[1])) & 0xFFFFFULL;
  return std::bit_cast<std::int64_t>((x << 42) | (z << 20) | y);
}

[[nodiscard]] inline std::array<std::int32_t, 3> unpack_section_pos(std::int64_t v) noexcept {
  const auto bits = static_cast<std::uint64_t>(v);
  return {detail::sign_extend(bits >> 42, 22), detail::sign_extend(bits, 20),
          detail::sign_extend(bits >> 20, 22)};
}

struct SectionPos { using value_type = std::array<std::int32_t, 3>;
  static value_type read(Reader& r) { return unpack_section_pos(r.i64()); }
  static void write(const value_type& v, Writer& w) { w.i64(pack_section_pos(v)); } };

// ByteBufCodecs.BIT_SET: Java BitSet.toByteArray drops trailing zero bytes.
struct BitSet { using value_type = std::vector<std::uint8_t>;
  static value_type read(Reader& r) { return r.byte_array(r.remaining()); }
  static void write(const value_type& v, Writer& w) {
    std::size_t len = 0;
    for (std::size_t i = v.size(); i-- > 0;) {
      if (v[i] != 0) { len = i + 1; break; }
    }
    w.byte_array(std::span<const std::uint8_t>(v).first(len));
  } };

[[nodiscard]] inline bool bit(std::span<const std::uint8_t> set, std::size_t i) noexcept {
  return i / 8 < set.size() && ((set[i / 8] >> (i % 8)) & 1u) != 0;
}

inline void set_bit(std::vector<std::uint8_t>& set, std::size_t i) {
  if (set.size() <= i / 8) set.resize(i / 8 + 1, 0);
  set[i / 8] |= static_cast<std::uint8_t>(1u << (i % 8));
}

// LpVec3: low-precision velocity (Vec3.LP_STREAM_CODEC).
struct LpVec3 { using value_type = std::array<double, 3>;
private:
  [[nodiscard]] static double unpack(std::uint64_t v) noexcept {
    return std::min(static_cast<double>(v & 32767u), 32766.0) * 2.0 / 32766.0 - 1.0;
  }
  [[nodiscard]] static std::uint64_t pack(double v) noexcept {
    return detail::saturating_u64((v * 0.5 + 0.5) * 32766.0);
  }
  [[nodiscard]] static double sanitize(double v) noexcept {
    return std::isnan(v) ? 0.0 : std::clamp(v, -1.7179869183e10, 1.7179869183e10);
  }

public:
  static value_type read(Reader& r) {
    const std::uint64_t lowest = r.u8();
    if (lowest == 0) return {0.0, 0.0, 0.0};
    const std::uint64_t middle = r.u8();
    const std::uint64_t highest = r.u32();
    const std::uint64_t buffer = (highest << 16) | (middle << 8) | lowest;
    std::uint64_t scale = lowest & 3u;
    if ((lowest & 4u) == 4u) {
      scale |= static_cast<std::uint64_t>(static_cast<std::uint32_t>(r.varint())) << 2;
    }
    const double s = static_cast<double>(scale);
    return {unpack(buffer >> 3) * s, unpack(buffer >> 18) * s, unpack(buffer >> 33) * s};
  }

  static void write(const value_type& v, Writer& w) {
    const double x = sanitize(v[0]);
    const double y = sanitize(v[1]);
    const double z = sanitize(v[2]);
    const double length = std::max({std::abs(x), std::abs(y), std::abs(z)});
    if (length < 3.051944088384301e-5) {
      w.u8(0);
      return;
    }
    const std::uint64_t scale = detail::saturating_u64(std::ceil(length));
    const bool partial = (scale & 3u) != scale;
    const std::uint64_t markers = partial ? ((scale & 3u) | 4u) : scale;
    const double s = static_cast<double>(scale);
    const std::uint64_t buffer = markers | (pack(x / s) << 3) | (pack(y / s) << 18) |
                                 (pack(z / s) << 33);
    w.u8(static_cast<std::uint8_t>(buffer));
    w.u8(static_cast<std::uint8_t>(buffer >> 8));
    w.i32(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(buffer >> 16)));
    if (partial) {
      w.varint(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(scale >> 2)));
    }
  }

  [[nodiscard]] static value_type quantize(const value_type& v) {
    Writer w;
    write(v, w);
    Reader r(w.data);
    return read(r);
  }
};

[[nodiscard]] inline std::int8_t pack_degrees(float deg) noexcept {
  const auto packed = static_cast<std::int32_t>(std::floor(deg * 256.0f / 360.0f));
  return static_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::uint32_t>(packed)));
}

[[nodiscard]] inline float unpack_degrees(std::int8_t b) noexcept {
  return static_cast<float>(b) * 360.0f / 256.0f;
}

} // namespace facile::protocol
