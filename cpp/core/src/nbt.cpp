#include "facile/core/nbt.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <iterator>
#include <ostream>
#include <stdexcept>

namespace facile::core::nbt {
namespace {

// ---------------------------------------------------------------------------
// WTF-8 <-> UTF-16 units
//
// A Java string can hold unpaired surrogates. Rust keeps those in JavaString.
// A std::string cannot, so we carry them as WTF-8: unpaired surrogate code
// points encoded as their own 3-byte sequence, which round-trips losslessly.
// ---------------------------------------------------------------------------

std::string units_to_wtf8(const std::vector<char16_t>& units) {
  std::string out;
  out.reserve(units.size());
  for (std::size_t i = 0; i < units.size(); ++i) {
    std::uint32_t cp = units[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < units.size() && units[i + 1] >= 0xDC00 &&
        units[i + 1] <= 0xDFFF) {
      cp = 0x10000 + ((cp - 0xD800) << 10) + (units[i + 1] - 0xDC00);
      ++i;
    }
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

// UTF-8/WTF-8 -> UTF-16 units. Surrogate code points are accepted (WTF-8);
// anything malformed returns nullopt.
std::optional<std::vector<char16_t>> wtf8_to_units(std::string_view s) {
  std::vector<char16_t> units;
  units.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const auto b = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0;
    std::size_t size = 0;
    if (b < 0x80) {
      cp = b;
      size = 1;
    } else if ((b & 0xE0) == 0xC0) {
      cp = b & 0x1F;
      size = 2;
    } else if ((b & 0xF0) == 0xE0) {
      cp = b & 0x0F;
      size = 3;
    } else if ((b & 0xF8) == 0xF0) {
      cp = b & 0x07;
      size = 4;
    } else {
      return std::nullopt;
    }
    if (i + size > s.size()) return std::nullopt;
    for (std::size_t k = 1; k < size; ++k) {
      const auto c = static_cast<unsigned char>(s[i + k]);
      if ((c & 0xC0) != 0x80) return std::nullopt;
      cp = (cp << 6) | (c & 0x3F);
    }
    if ((size == 2 && cp < 0x80) || (size == 3 && cp < 0x800) || (size == 4 && cp < 0x10000) ||
        cp > 0x10FFFF) {
      return std::nullopt;
    }
    if (cp < 0x10000) {
      units.push_back(static_cast<char16_t>(cp));
    } else {
      const std::uint32_t v = cp - 0x10000;
      units.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
      units.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
    }
    i += size;
  }
  return units;
}

// DataInput.readUTF's decoding: accepts its overlong sequences.
std::optional<std::vector<char16_t>> modified_utf8_to_units(std::span<const std::uint8_t> bytes) {
  std::vector<char16_t> units;
  units.reserve(bytes.size());
  std::size_t i = 0;
  const std::size_t len = bytes.size();
  while (i < len) {
    const std::uint8_t b = bytes[i];
    char16_t unit = 0;
    std::size_t size = 0;
    if (b <= 0x7F) {
      unit = b;
      size = 1;
    } else if (b >= 0xC0 && b <= 0xDF && i + 1 < len && (bytes[i + 1] & 0xC0) == 0x80) {
      unit = static_cast<char16_t>((static_cast<std::uint16_t>(b & 0x1F) << 6) |
                                   (bytes[i + 1] & 0x3F));
      size = 2;
    } else if (b >= 0xE0 && b <= 0xEF && i + 2 < len && (bytes[i + 1] & 0xC0) == 0x80 &&
               (bytes[i + 2] & 0xC0) == 0x80) {
      unit = static_cast<char16_t>((static_cast<std::uint16_t>(b & 0x0F) << 12) |
                                   (static_cast<std::uint16_t>(bytes[i + 1] & 0x3F) << 6) |
                                   (bytes[i + 2] & 0x3F));
      size = 3;
    } else {
      return std::nullopt;
    }
    units.push_back(unit);
    i += size;
  }
  return units;
}

std::vector<std::uint8_t> units_to_modified_utf8(const std::vector<char16_t>& units) {
  std::vector<std::uint8_t> out;
  for (const char16_t c : units) {
    if (c >= 1 && c <= 0x7F) {
      out.push_back(static_cast<std::uint8_t>(c));
    } else if (c <= 0x7FF) {
      out.push_back(static_cast<std::uint8_t>(0xC0 | (c >> 6)));
      out.push_back(static_cast<std::uint8_t>(0x80 | (c & 0x3F)));
    } else {
      out.push_back(static_cast<std::uint8_t>(0xE0 | (c >> 12)));
      out.push_back(static_cast<std::uint8_t>(0x80 | ((c >> 6) & 0x3F)));
      out.push_back(static_cast<std::uint8_t>(0x80 | (c & 0x3F)));
    }
  }
  return out;
}

std::size_t modified_utf8_length(const std::vector<char16_t>& units) {
  std::size_t len = 0;
  for (const char16_t c : units) {
    if (c >= 1 && c <= 0x7F) {
      len += 1;
    } else if (c <= 0x7FF) {
      len += 2;
    } else {
      len += 3;
    }
  }
  return len;
}

// A list element read from a wrapper compound is unwrapped: ListTag.addAndUnwrap
// makes a single empty-named member the element itself.
void unwrap_list_element(Tag& value) {
  if (auto* map = value.as_compound()) {
    if (map->size() == 1) {
      auto it = map->begin();
      if (it->first.empty()) {
        Tag inner = std::move(it->second);
        value = std::move(inner);
      }
    }
  }
}

bool is_wrapper(const Tag& value) {
  const auto* map = value.as_compound();
  return map != nullptr && map->size() == 1 && map->count(std::string()) != 0;
}

std::size_t sat_sub(std::size_t a, std::size_t b) { return a > b ? a - b : 0; }

// ---------------------------------------------------------------------------
// Reader
// ---------------------------------------------------------------------------

class Reader {
public:
  Reader(std::span<const std::uint8_t> bytes, Limits limits, Error* error)
      : bytes_(bytes), limits_(limits), error_(error) {}

  [[nodiscard]] std::size_t offset() const { return offset_; }

  bool byte(std::uint8_t& out) {
    std::span<const std::uint8_t> piece;
    if (!take(1, piece)) return false;
    out = piece[0];
    return true;
  }

  bool number(int width, std::uint64_t& out) {
    std::span<const std::uint8_t> piece;
    if (!take(static_cast<std::size_t>(width), piece)) return false;
    std::uint64_t value = 0;
    for (int i = 0; i < width; ++i) value = (value << 8) | piece[static_cast<std::size_t>(i)];
    out = value;
    return true;
  }

  bool count(std::size_t element_bytes, std::size_t& out) {
    std::uint64_t raw = 0;
    if (!number(4, raw)) return false;
    const auto signed_count = static_cast<std::int32_t>(static_cast<std::uint32_t>(raw));
    if (signed_count < 0) return fail("negative collection length");
    const auto count = static_cast<std::size_t>(signed_count);
    if (element_bytes != 0 && count > SIZE_MAX / element_bytes) return fail("length overflow");
    const std::size_t size = count * element_bytes;
    if (size > sat_sub(bytes_.size(), offset_) ||
        size > sat_sub(limits_.max_bytes, offset_)) {
      return fail("collection exceeds available bytes");
    }
    out = count;
    return true;
  }

  bool string(std::string& out) {
    std::uint64_t raw = 0;
    if (!number(2, raw)) return false;
    std::span<const std::uint8_t> piece;
    if (!take(static_cast<std::size_t>(raw), piece)) return false;
    auto units = modified_utf8_to_units(piece);
    if (!units) return fail("invalid Java modified UTF-8");
    out = units_to_wtf8(*units);
    return true;
  }

  // StringTag.skipString: a file root's name is read unreading, so a name that
  // isn't modified UTF-8 becomes empty rather than refusing the file.
  bool root_name(std::string& out) {
    std::uint64_t raw = 0;
    if (!number(2, raw)) return false;
    std::span<const std::uint8_t> piece;
    if (!take(static_cast<std::size_t>(raw), piece)) return false;
    auto units = modified_utf8_to_units(piece);
    out = units ? units_to_wtf8(*units) : std::string();
    return true;
  }

  bool entry(std::uint8_t id, std::size_t depth) {
    if (nodes_ >= limits_.max_nodes) return fail("node limit exceeded");
    ++nodes_;
    if ((id == 9 || id == 10) && depth >= limits_.max_depth) return fail("depth limit exceeded");
    return true;
  }

  bool list_header(std::uint8_t& element_id, std::size_t& length) {
    if (!byte(element_id)) return false;
    if (!count(0, length)) return false;
    if (length > 0 && (element_id == 0 || element_id > 12)) {
      return fail("invalid list element type");
    }
    if (length > sat_sub(limits_.max_nodes, nodes_)) return fail("node limit exceeded");
    if (length > sat_sub(bytes_.size(), offset_)) return fail("truncated list");
    return true;
  }

  bool payload(std::uint8_t id, std::size_t depth, Tag& out) {
    if (!entry(id, depth)) return false;
    switch (id) {
      case 0:
        out = Tag::end();
        return true;
      case 1: {
        std::uint8_t v = 0;
        if (!byte(v)) return false;
        out = Tag::byte(static_cast<std::int8_t>(v));
        return true;
      }
      case 2: {
        std::uint64_t v = 0;
        if (!number(2, v)) return false;
        out = Tag::short_(static_cast<std::int16_t>(v));
        return true;
      }
      case 3: {
        std::uint64_t v = 0;
        if (!number(4, v)) return false;
        out = Tag::int_(static_cast<std::int32_t>(v));
        return true;
      }
      case 4: {
        std::uint64_t v = 0;
        if (!number(8, v)) return false;
        out = Tag::long_(static_cast<std::int64_t>(v));
        return true;
      }
      case 5: {
        std::uint64_t raw = 0;
        if (!number(4, raw)) return false;
        float f = std::bit_cast<float>(static_cast<std::uint32_t>(raw));
        if (f == 0.0F) f = 0.0F; // reading normalizes negative zero
        out = Tag{f};
        return true;
      }
      case 6: {
        std::uint64_t raw = 0;
        if (!number(8, raw)) return false;
        double d = std::bit_cast<double>(raw);
        if (d == 0.0) d = 0.0;
        out = Tag{d};
        return true;
      }
      case 7: {
        std::size_t len = 0;
        if (!count(1, len)) return false;
        std::span<const std::uint8_t> piece;
        if (!take(len, piece)) return false;
        out = Tag::byte_array(std::vector<std::uint8_t>(piece.begin(), piece.end()));
        return true;
      }
      case 8: {
        std::string s;
        if (!string(s)) return false;
        out = Tag::string(std::move(s));
        return true;
      }
      case 9: {
        std::uint8_t element_id = 0;
        std::size_t len = 0;
        if (!list_header(element_id, len)) return false;
        List values;
        values.reserve(std::min<std::size_t>(len, 4096));
        for (std::size_t i = 0; i < len; ++i) {
          Tag value;
          if (!payload(element_id, depth + 1, value)) return false;
          unwrap_list_element(value);
          values.push_back(std::move(value));
        }
        out = Tag::list(std::move(values));
        return true;
      }
      case 10: {
        Compound map;
        while (true) {
          std::uint8_t child = 0;
          if (!byte(child)) return false;
          if (child == 0) break;
          std::string name;
          if (!string(name)) return false;
          Tag value;
          if (!payload(child, depth + 1, value)) return false;
          map[name] = std::move(value); // Java maps retain the last duplicate key
        }
        out = Tag::compound(std::move(map));
        return true;
      }
      case 11: {
        std::size_t len = 0;
        if (!count(4, len)) return false;
        std::vector<std::int32_t> values;
        values.reserve(std::min<std::size_t>(len, 4096));
        for (std::size_t i = 0; i < len; ++i) {
          std::uint64_t v = 0;
          if (!number(4, v)) return false;
          values.push_back(static_cast<std::int32_t>(v));
        }
        out = Tag::int_array(std::move(values));
        return true;
      }
      case 12: {
        std::size_t len = 0;
        if (!count(8, len)) return false;
        std::vector<std::int64_t> values;
        values.reserve(std::min<std::size_t>(len, 4096));
        for (std::size_t i = 0; i < len; ++i) {
          std::uint64_t v = 0;
          if (!number(8, v)) return false;
          values.push_back(static_cast<std::int64_t>(v));
        }
        out = Tag::long_array(std::move(values));
        return true;
      }
      default:
        return fail("unknown tag type");
    }
  }

private:
  bool fail(const char* reason) {
    if (!failed_) {
      failed_ = true;
      if (error_ != nullptr) *error_ = Error{offset_, reason};
    }
    return false;
  }

  bool take(std::size_t n, std::span<const std::uint8_t>& out) {
    const std::size_t end = offset_ + n;
    if (end < offset_) return fail("length overflow");
    if (end > limits_.max_bytes) return fail("byte limit exceeded");
    if (end > bytes_.size()) return fail("truncated input");
    out = bytes_.subspan(offset_, n);
    offset_ = end;
    return true;
  }

  std::span<const std::uint8_t> bytes_;
  std::size_t offset_ = 0;
  Limits limits_;
  std::size_t nodes_ = 0;
  Error* error_ = nullptr;
  bool failed_ = false;
};

// ---------------------------------------------------------------------------
// Writer
// ---------------------------------------------------------------------------

class Writer {
public:
  Writer(Limits limits, bool empty_long_strings, bool canonical_nan, Error* error)
      : limits_(limits),
        empty_long_strings_(empty_long_strings),
        canonical_nan_(canonical_nan),
        error_(error) {}

  [[nodiscard]] const std::vector<std::uint8_t>& bytes() const { return bytes_; }
  [[nodiscard]] std::vector<std::uint8_t> release() { return std::move(bytes_); }

  bool put_byte(std::uint8_t value) { return put(&value, 1); }

  bool number(int width, std::uint64_t value) {
    std::uint8_t buf[8] = {};
    for (int i = width - 1; i >= 0; --i) {
      buf[i] = static_cast<std::uint8_t>(value & 0xFF);
      value >>= 8;
    }
    return put(buf, static_cast<std::size_t>(width));
  }

  bool count(std::size_t len) {
    if (len > static_cast<std::size_t>(INT32_MAX)) return fail("collection too long");
    return number(4, static_cast<std::uint64_t>(len));
  }

  bool string(const std::string& s) {
    auto units = wtf8_to_units(s);
    if (!units) return fail("invalid UTF-8 string");
    const std::size_t len = modified_utf8_length(*units);
    if (len > 0xFFFF) {
      if (empty_long_strings_) return number(2, 0);
      return fail("modified UTF-8 exceeds 65535 bytes");
    }
    if (!number(2, len)) return false;
    if (len == units->size()) {
      // All units are in 1..=127: one byte each. Batch when it fits.
      if (len <= sat_sub(limits_.max_bytes, bytes_.size())) {
        for (const char16_t c : *units) bytes_.push_back(static_cast<std::uint8_t>(c));
        return true;
      }
    }
    const auto encoded = units_to_modified_utf8(*units);
    return put(encoded.data(), encoded.size());
  }

  bool payload(const Tag& tag, std::size_t depth) {
    if (nodes_ >= limits_.max_nodes) return fail("node limit exceeded");
    ++nodes_;
    const Type type = tag.type();
    if ((type == Type::List || type == Type::Compound) && depth >= limits_.max_depth) {
      return fail("depth limit exceeded");
    }
    switch (type) {
      case Type::End:
        return true;
      case Type::Byte:
        return put_byte(static_cast<std::uint8_t>(std::get<std::int8_t>(tag.value)));
      case Type::Short:
        return number(2, static_cast<std::uint16_t>(std::get<std::int16_t>(tag.value)));
      case Type::Int:
        return number(4, static_cast<std::uint32_t>(std::get<std::int32_t>(tag.value)));
      case Type::Long:
        return number(8, static_cast<std::uint64_t>(std::get<std::int64_t>(tag.value)));
      case Type::Float: {
        const float f = std::get<float>(tag.value);
        const std::uint32_t bits =
            (canonical_nan_ && std::isnan(f)) ? 0x7FC00000u : std::bit_cast<std::uint32_t>(f);
        return number(4, bits);
      }
      case Type::Double: {
        const double d = std::get<double>(tag.value);
        const std::uint64_t bits =
            (canonical_nan_ && std::isnan(d)) ? 0x7FF8000000000000ull : std::bit_cast<std::uint64_t>(d);
        return number(8, bits);
      }
      case Type::ByteArray: {
        const auto& values = std::get<std::vector<std::uint8_t>>(tag.value);
        if (!count(values.size())) return false;
        return put(values.data(), values.size());
      }
      case Type::String:
        return string(std::get<std::string>(tag.value));
      case Type::List:
        return list(*std::get<std::shared_ptr<List>>(tag.value), depth);
      case Type::Compound: {
        const auto& map = *std::get<std::shared_ptr<Compound>>(tag.value);
        for (const auto& [name, value] : map) {
          if (value.type() == Type::End) return fail("End cannot be a named value");
          if (!put_byte(static_cast<std::uint8_t>(value.type()))) return false;
          if (!string(name)) return false;
          if (!payload(value, depth + 1)) return false;
        }
        return put_byte(0);
      }
      case Type::IntArray: {
        const auto& values = std::get<std::vector<std::int32_t>>(tag.value);
        if (!count(values.size())) return false;
        for (const auto item : values) {
          if (!number(4, static_cast<std::uint32_t>(item))) return false;
        }
        return true;
      }
      case Type::LongArray: {
        const auto& values = std::get<std::vector<std::int64_t>>(tag.value);
        if (!count(values.size())) return false;
        for (const auto item : values) {
          if (!number(8, static_cast<std::uint64_t>(item))) return false;
        }
        return true;
      }
    }
    return fail("unknown tag type");
  }

private:
  bool fail(const char* reason) {
    if (!failed_) {
      failed_ = true;
      if (error_ != nullptr) *error_ = Error{bytes_.size(), reason};
    }
    return false;
  }

  bool put(const std::uint8_t* data, std::size_t n) {
    if (n > sat_sub(limits_.max_bytes, bytes_.size())) return fail("byte limit exceeded");
    bytes_.insert(bytes_.end(), data, data + n);
    return true;
  }

  bool list(const List& values, std::size_t depth) {
    for (const auto& value : values) {
      if (value.type() == Type::End) return fail("End cannot be a list element");
    }
    std::uint8_t id = values.empty() ? 0 : static_cast<std::uint8_t>(values.front().type());
    for (const auto& value : values) {
      if (static_cast<std::uint8_t>(value.type()) != id) {
        id = 10;
        break;
      }
    }
    if (!put_byte(id)) return false;
    if (!count(values.size())) return false;
    for (const auto& value : values) {
      const bool wrapper = is_wrapper(value);
      if (id == 10 && (value.type() != Type::Compound || wrapper)) {
        // Emit one synthetic compound layer without cloning the tree.
        if (depth + 1 >= limits_.max_depth) return fail("depth limit exceeded");
        if (nodes_ >= limits_.max_nodes) return fail("node limit exceeded");
        ++nodes_;
        if (!put_byte(static_cast<std::uint8_t>(value.type()))) return false;
        if (!string(std::string())) return false;
        if (!payload(value, depth + 2)) return false;
        if (!put_byte(0)) return false;
      } else {
        if (!payload(value, depth + 1)) return false;
      }
    }
    return true;
  }

  std::vector<std::uint8_t> bytes_;
  Limits limits_;
  std::size_t nodes_ = 0;
  bool empty_long_strings_;
  bool canonical_nan_;
  Error* error_ = nullptr;
  bool failed_ = false;
};

// ---------------------------------------------------------------------------
// SNBT parser (TagParser)
// ---------------------------------------------------------------------------

constexpr std::size_t kSnbtMaxDepth = 512;

bool parse_i64_strict(std::string_view body, std::int64_t lo, std::int64_t hi, std::int64_t& out) {
  if (body.empty()) return false;
  const std::string tmp(body);
  char* end = nullptr;
  errno = 0;
  const long long value = std::strtoll(tmp.c_str(), &end, 10);
  if (end != tmp.c_str() + tmp.size() || errno == ERANGE) return false;
  if (value < lo || value > hi) return false;
  out = value;
  return true;
}

bool parse_f32_strict(std::string_view body, float& out) {
  if (body.empty()) return false;
  const std::string tmp(body);
  char* end = nullptr;
  errno = 0;
  const float value = std::strtof(tmp.c_str(), &end);
  if (end != tmp.c_str() + tmp.size()) return false;
  out = value;
  return true;
}

bool parse_f64_strict(std::string_view body, double& out) {
  if (body.empty()) return false;
  const std::string tmp(body);
  char* end = nullptr;
  errno = 0;
  const double value = std::strtod(tmp.c_str(), &end);
  if (end != tmp.c_str() + tmp.size()) return false;
  out = value;
  return true;
}

Tag snbt_scalar(std::string_view word) {
  if (word == "true") return Tag::byte(1);
  if (word == "false") return Tag::byte(0);

  std::string lower(word);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  char suffix = 0;
  std::string_view body = word;
  const char last = lower.empty() ? '\0' : lower.back();
  if (last == 'b' || last == 's' || last == 'l' || last == 'f' || last == 'd') {
    suffix = last;
    body = word.substr(0, word.size() - 1);
  }
  // Only digits (and an exponent) make a number; a word like `nan` is a string.
  for (const char c : body) {
    const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (alpha && c != 'e' && c != 'E') return Tag::string(std::string(word));
  }

  std::int64_t iv = 0;
  float fv = 0.0F;
  double dv = 0.0;
  switch (suffix) {
    case 'b':
      if (parse_i64_strict(body, INT8_MIN, INT8_MAX, iv)) return Tag::byte(static_cast<std::int8_t>(iv));
      break;
    case 's':
      if (parse_i64_strict(body, INT16_MIN, INT16_MAX, iv)) return Tag::short_(static_cast<std::int16_t>(iv));
      break;
    case 'l':
      if (parse_i64_strict(body, INT64_MIN, INT64_MAX, iv)) return Tag::long_(iv);
      break;
    case 'f':
      if (parse_f32_strict(body, fv)) {
        if (fv == 0.0F) fv = 0.0F;
        return Tag::float_(fv);
      }
      break;
    case 'd':
      if (parse_f64_strict(body, dv)) {
        if (dv == 0.0) dv = 0.0;
        return Tag::double_(dv);
      }
      break;
    default:
      if (body.find('.') != std::string_view::npos || body.find('e') != std::string_view::npos ||
          body.find('E') != std::string_view::npos) {
        if (parse_f64_strict(body, dv)) {
          if (dv == 0.0) dv = 0.0;
          return Tag::double_(dv);
        }
      } else if (parse_i64_strict(body, INT32_MIN, INT32_MAX, iv)) {
        return Tag::int_(static_cast<std::int32_t>(iv));
      }
      break;
  }
  return Tag::string(std::string(word));
}

class Snbt {
public:
  Snbt(std::string_view text, std::string* error) : text_(text), error_(error) {}

  std::optional<Tag> value() {
    if (auto c = peek()) {
      if (*c == '{') {
        if (!enter()) return std::nullopt;
        auto tag = compound();
        --depth_;
        return tag;
      }
      if (*c == '[') {
        if (!enter()) return std::nullopt;
        auto tag = list();
        --depth_;
        return tag;
      }
      if (*c == '"' || *c == '\'') {
        std::string s;
        if (!string(s)) return std::nullopt;
        return Tag::string(std::move(s));
      }
    }
    std::string word;
    if (!string(word)) return std::nullopt;
    return snbt_scalar(word);
  }

  [[nodiscard]] std::size_t index() const { return i_; }

private:
  std::optional<char> peek() {
    skip();
    if (i_ >= text_.size()) return std::nullopt;
    return text_[i_];
  }

  void skip() {
    while (i_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[i_]))) ++i_;
  }

  bool fail(std::string message) {
    if (error_ != nullptr) *error_ = std::move(message);
    return false;
  }

  bool enter() {
    if (depth_ >= kSnbtMaxDepth) {
      fail("tag nesting too deep at " + std::to_string(i_));
      return false;
    }
    ++depth_;
    return true;
  }

  bool expect(char c) {
    if (peek() == c) {
      ++i_;
      return true;
    }
    fail(std::string("expected '") + c + "' at " + std::to_string(i_));
    return false;
  }

  static bool bare(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.' || c == '+';
  }

  bool string(std::string& out) {
    const auto first = peek();
    if (first && (*first == '"' || *first == '\'')) {
      const char quote = *first;
      ++i_;
      std::string result;
      while (i_ < text_.size()) {
        const char c = text_[i_++];
        if (c == '\\') {
          if (i_ < text_.size()) {
            const char n = text_[i_++];
            result.push_back(n == 'n' ? '\n' : n == 't' ? '\t' : n);
          }
        } else if (c == quote) {
          out = std::move(result);
          return true;
        } else {
          result.push_back(c);
        }
      }
      return fail("unterminated string");
    }
    const std::size_t start = i_;
    while (i_ < text_.size() && bare(text_[i_])) ++i_;
    if (start == i_) return fail("expected a value at " + std::to_string(start));
    out.assign(text_.substr(start, i_ - start));
    return true;
  }

  std::optional<Tag> compound() {
    ++i_; // '{'
    Compound map;
    if (peek() == '}') {
      ++i_;
      return Tag::compound(std::move(map));
    }
    while (true) {
      std::string key;
      if (!string(key)) return std::nullopt;
      if (!expect(':')) return std::nullopt;
      auto value = this->value();
      if (!value) return std::nullopt;
      map[key] = std::move(*value);
      const auto next = peek();
      if (next && *next == ',') {
        ++i_;
        if (peek() == '}') {
          ++i_;
          return Tag::compound(std::move(map));
        }
      } else if (next && *next == '}') {
        ++i_;
        return Tag::compound(std::move(map));
      } else {
        fail("expected ',' or '}' at " + std::to_string(i_));
        return std::nullopt;
      }
    }
  }

  std::optional<Tag> list() {
    ++i_; // '['
    char typed = 0;
    if (i_ + 1 < text_.size()) {
      const char t = text_[i_];
      if ((t == 'B' || t == 'I' || t == 'L') && text_[i_ + 1] == ';') {
        typed = t;
        i_ += 2;
      }
    }
    List items;
    if (peek() != ']') {
      while (true) {
        auto value = this->value();
        if (!value) return std::nullopt;
        items.push_back(std::move(*value));
        const auto next = peek();
        if (next && *next == ',') {
          ++i_;
          if (peek() == ']') break;
        } else if (next && *next == ']') {
          break;
        } else {
          fail("expected ',' or ']' at " + std::to_string(i_));
          return std::nullopt;
        }
      }
    }
    ++i_; // ']'
    auto as_long = [](const Tag& t) -> std::int64_t {
      switch (t.type()) {
        case Type::Byte: return std::get<std::int8_t>(t.value);
        case Type::Short: return std::get<std::int16_t>(t.value);
        case Type::Int: return std::get<std::int32_t>(t.value);
        case Type::Long: return std::get<std::int64_t>(t.value);
        default: return 0;
      }
    };
    switch (typed) {
      case 'B': {
        std::vector<std::uint8_t> values;
        values.reserve(items.size());
        for (const auto& item : items) values.push_back(static_cast<std::uint8_t>(as_long(item)));
        return Tag::byte_array(std::move(values));
      }
      case 'I': {
        std::vector<std::int32_t> values;
        values.reserve(items.size());
        for (const auto& item : items) values.push_back(static_cast<std::int32_t>(as_long(item)));
        return Tag::int_array(std::move(values));
      }
      case 'L': {
        std::vector<std::int64_t> values;
        values.reserve(items.size());
        for (const auto& item : items) values.push_back(as_long(item));
        return Tag::long_array(std::move(values));
      }
      default:
        return Tag::list(std::move(items));
    }
  }

  std::string_view text_;
  std::size_t i_ = 0;
  std::size_t depth_ = 0;
  std::string* error_ = nullptr;
};

} // namespace

// ---------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------

Limits Limits::tables() {
  Limits limits;
  limits.max_bytes = std::size_t{1} << 30;
  limits.max_nodes = 128'000'000u;
  limits.max_depth = 512;
  return limits;
}

Limits Limits::saved() {
  Limits limits;
  limits.max_bytes = std::size_t{1} << 30;
  limits.max_nodes = SIZE_MAX;
  limits.max_depth = 512;
  return limits;
}

Limits Limits::templates() {
  Limits limits;
  limits.max_bytes = std::size_t{1} << 28;
  limits.max_nodes = SIZE_MAX;
  limits.max_depth = 512;
  return limits;
}

// ---------------------------------------------------------------------------
// File root / network root
// ---------------------------------------------------------------------------

std::optional<std::vector<std::uint8_t>> write_named(const NamedTag& named, const Limits& limits,
                                                     Error* error) {
  Writer writer(limits, /*empty_long_strings=*/true, /*canonical_nan=*/true, error);
  const auto id = static_cast<std::uint8_t>(named.tag.type());
  if (!writer.put_byte(id)) return std::nullopt;
  if (id != 0 && !writer.string(named.name)) return std::nullopt;
  if (!writer.payload(named.tag, 0)) return std::nullopt;
  return writer.release();
}

std::optional<NamedTag> read_named(std::span<const std::uint8_t> bytes, const Limits& limits,
                                   Error* error) {
  Reader reader(bytes, limits, error);
  std::uint8_t id = 0;
  if (!reader.byte(id)) return std::nullopt;
  std::string name;
  if (id != 0 && !reader.root_name(name)) return std::nullopt;
  Tag tag;
  if (!reader.payload(id, 0, tag)) return std::nullopt;
  return NamedTag{std::move(name), std::move(tag)};
}

std::optional<NamedTag> read_named_bytes(std::span<const std::uint8_t> bytes, const Limits& limits,
                                         Error* error) {
  return read_named(bytes, limits, error);
}

std::optional<std::vector<std::uint8_t>> write_network(const Tag& tag, const Limits& limits,
                                                       Error* error) {
  Writer writer(limits, /*empty_long_strings=*/false, /*canonical_nan=*/false, error);
  if (!writer.put_byte(static_cast<std::uint8_t>(tag.type()))) return std::nullopt;
  if (!writer.payload(tag, 0)) return std::nullopt;
  return writer.release();
}

std::optional<Tag> read_network(std::span<const std::uint8_t> bytes, const Limits& limits,
                                Error* error) {
  Reader reader(bytes, limits, error);
  std::uint8_t id = 0;
  if (!reader.byte(id)) return std::nullopt;
  Tag tag;
  if (!reader.payload(id, 0, tag)) return std::nullopt;
  return tag;
}

// ---------------------------------------------------------------------------
// SNBT
// ---------------------------------------------------------------------------

std::optional<Tag> parse_snbt(std::string_view text, std::size_t* used, std::string* error) {
  Snbt parser(text, error);
  auto tag = parser.value();
  if (used != nullptr) *used = parser.index();
  return tag;
}

// ---------------------------------------------------------------------------
// compareNbt
// ---------------------------------------------------------------------------

bool compare_nbt(const Tag& expected, const Tag* actual) {
  if (actual == nullptr) return false;
  if (expected.type() != actual->type()) return false;
  switch (expected.type()) {
    case Type::Compound: {
      const auto& e = *expected.as_compound();
      const auto& a = *actual->as_compound();
      if (a.size() < e.size()) return false;
      for (const auto& [key, value] : e) {
        auto it = a.find(key);
        if (it == a.end() || !compare_nbt(value, &it->second)) return false;
      }
      return true;
    }
    case Type::List: {
      const auto& e = *expected.as_list();
      const auto& a = *actual->as_list();
      if (e.empty()) return a.empty();
      if (a.size() < e.size()) return false;
      for (const auto& x : e) {
        bool found = false;
        for (const auto& y : a) {
          if (compare_nbt(x, &y)) {
            found = true;
            break;
          }
        }
        if (!found) return false;
      }
      return true;
    }
    default:
      return expected == *actual;
  }
}

// ---------------------------------------------------------------------------
// Java modified UTF-8 (public helpers)
// ---------------------------------------------------------------------------

std::optional<std::string> decode_modified_utf8(std::span<const std::uint8_t> bytes) {
  auto units = modified_utf8_to_units(bytes);
  if (!units) return std::nullopt;
  return units_to_wtf8(*units);
}

std::optional<std::vector<std::uint8_t>> encode_modified_utf8(std::string_view utf8) {
  auto units = wtf8_to_units(utf8);
  if (!units) return std::nullopt;
  return units_to_modified_utf8(*units);
}

// ---------------------------------------------------------------------------
// Legacy stream API
// ---------------------------------------------------------------------------

void write_named(std::ostream& out, const NamedTag& named) {
  Error error;
  auto bytes = write_named(named, Limits{}, &error);
  if (!bytes) {
    throw std::runtime_error("NBT write failed: " + error.reason + " at byte " +
                             std::to_string(error.offset));
  }
  if (!bytes->empty()) {
    out.write(reinterpret_cast<const char*>(bytes->data()),
              static_cast<std::streamsize>(bytes->size()));
  }
}

std::optional<NamedTag> read_named(std::istream& in) {
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in),
                                  std::istreambuf_iterator<char>()};
  Error error;
  return read_named(std::span<const std::uint8_t>(bytes), Limits{}, &error);
}

std::vector<std::uint8_t> write_named_bytes(const NamedTag& named) {
  Error error;
  auto bytes = write_named(named, Limits{}, &error);
  if (!bytes) {
    throw std::runtime_error("NBT write failed: " + error.reason + " at byte " +
                             std::to_string(error.offset));
  }
  return std::move(*bytes);
}

std::optional<NamedTag> read_named_bytes(const std::vector<std::uint8_t>& bytes) {
  Error error;
  return read_named(std::span<const std::uint8_t>(bytes), Limits{}, &error);
}

// ---------------------------------------------------------------------------
// Tag
// ---------------------------------------------------------------------------

Type Tag::type() const {
  switch (value.index()) {
    case 0: return Type::End;
    case 1: return Type::Byte;
    case 2: return Type::Short;
    case 3: return Type::Int;
    case 4: return Type::Long;
    case 5: return Type::Float;
    case 6: return Type::Double;
    case 7: return Type::ByteArray;
    case 8: return Type::String;
    case 9: return Type::List;
    case 10: return Type::Compound;
    case 11: return Type::IntArray;
    case 12: return Type::LongArray;
    default: return Type::End;
  }
}

const Compound* Tag::as_compound() const {
  if (auto p = std::get_if<std::shared_ptr<Compound>>(&value)) return p->get();
  return nullptr;
}
Compound* Tag::as_compound() {
  if (auto p = std::get_if<std::shared_ptr<Compound>>(&value)) return p->get();
  return nullptr;
}
const List* Tag::as_list() const {
  if (auto p = std::get_if<std::shared_ptr<List>>(&value)) return p->get();
  return nullptr;
}
List* Tag::as_list() {
  if (auto p = std::get_if<std::shared_ptr<List>>(&value)) return p->get();
  return nullptr;
}
const Tag* Tag::get(const std::string& key) const {
  auto c = as_compound();
  if (!c) return nullptr;
  auto it = c->find(key);
  return it == c->end() ? nullptr : &it->second;
}
Tag* Tag::get(const std::string& key) {
  auto c = as_compound();
  if (!c) return nullptr;
  auto it = c->find(key);
  return it == c->end() ? nullptr : &it->second;
}

bool operator==(const Tag& a, const Tag& b) {
  if (a.value.index() != b.value.index()) return false;
  switch (a.type()) {
    case Type::End: return true;
    case Type::Byte: return std::get<std::int8_t>(a.value) == std::get<std::int8_t>(b.value);
    case Type::Short: return std::get<std::int16_t>(a.value) == std::get<std::int16_t>(b.value);
    case Type::Int: return std::get<std::int32_t>(a.value) == std::get<std::int32_t>(b.value);
    case Type::Long: return std::get<std::int64_t>(a.value) == std::get<std::int64_t>(b.value);
    // Compare IEEE bits, as Rust's derived PartialEq on Float(u32)/Double(u64) does:
    // NaN equals itself and negative zero differs from positive zero.
    case Type::Float:
      return std::bit_cast<std::uint32_t>(std::get<float>(a.value)) ==
             std::bit_cast<std::uint32_t>(std::get<float>(b.value));
    case Type::Double:
      return std::bit_cast<std::uint64_t>(std::get<double>(a.value)) ==
             std::bit_cast<std::uint64_t>(std::get<double>(b.value));
    case Type::ByteArray:
      return std::get<std::vector<std::uint8_t>>(a.value) ==
             std::get<std::vector<std::uint8_t>>(b.value);
    case Type::String: return std::get<std::string>(a.value) == std::get<std::string>(b.value);
    case Type::List:
      return *std::get<std::shared_ptr<List>>(a.value) == *std::get<std::shared_ptr<List>>(b.value);
    case Type::Compound:
      return *std::get<std::shared_ptr<Compound>>(a.value) ==
             *std::get<std::shared_ptr<Compound>>(b.value);
    case Type::IntArray:
      return std::get<std::vector<std::int32_t>>(a.value) ==
             std::get<std::vector<std::int32_t>>(b.value);
    case Type::LongArray:
      return std::get<std::vector<std::int64_t>>(a.value) ==
             std::get<std::vector<std::int64_t>>(b.value);
  }
  return false;
}

} // namespace facile::core::nbt
