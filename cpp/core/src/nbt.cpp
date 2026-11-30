#include "facile/core/nbt.hpp"

#include <cstring>
#include <istream>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace facile::core::nbt {
namespace {

template <class T>
void write_be(std::ostream& out, T value) {
  using U = std::make_unsigned_t<T>;
  U u = static_cast<U>(value);
  for (int i = sizeof(U) - 1; i >= 0; --i) {
    out.put(static_cast<char>((u >> (i * 8)) & 0xFF));
  }
}

template <class T>
bool read_be(std::istream& in, T& value) {
  using U = std::make_unsigned_t<T>;
  U u = 0;
  for (std::size_t i = 0; i < sizeof(U); ++i) {
    int c = in.get();
    if (c == EOF) return false;
    u = static_cast<U>((u << 8) | static_cast<std::uint8_t>(c));
  }
  value = static_cast<T>(u);
  return true;
}

bool write_string(std::ostream& out, const std::string& s) {
  if (s.size() > 0xFFFF) return false;
  write_be<std::uint16_t>(out, static_cast<std::uint16_t>(s.size()));
  out.write(s.data(), static_cast<std::streamsize>(s.size()));
  return static_cast<bool>(out);
}

bool read_string(std::istream& in, std::string& s) {
  std::uint16_t len = 0;
  if (!read_be(in, len)) return false;
  s.assign(len, '\0');
  if (len == 0) return true;
  in.read(s.data(), len);
  return static_cast<bool>(in);
}

bool write_payload(std::ostream& out, const Tag& tag);
bool read_payload(std::istream& in, Type type, Tag& tag);

bool write_payload(std::ostream& out, const Tag& tag) {
  switch (tag.type()) {
  case Type::End: return true;
  case Type::Byte: write_be(out, std::get<std::int8_t>(tag.value)); return static_cast<bool>(out);
  case Type::Short: write_be(out, std::get<std::int16_t>(tag.value)); return static_cast<bool>(out);
  case Type::Int: write_be(out, std::get<std::int32_t>(tag.value)); return static_cast<bool>(out);
  case Type::Long: write_be(out, std::get<std::int64_t>(tag.value)); return static_cast<bool>(out);
  case Type::Float: {
    const float f = std::get<float>(tag.value);
    std::uint32_t bits;
    static_assert(sizeof(float) == sizeof(std::uint32_t));
    std::memcpy(&bits, &f, sizeof(bits));
    write_be(out, bits); return static_cast<bool>(out);
  }
  case Type::Double: {
    const double d = std::get<double>(tag.value);
    std::uint64_t bits;
    static_assert(sizeof(double) == sizeof(std::uint64_t));
    std::memcpy(&bits, &d, sizeof(bits));
    write_be(out, bits); return static_cast<bool>(out);
  }
  case Type::ByteArray: {
    const auto& v = std::get<std::vector<std::uint8_t>>(tag.value);
    write_be(out, static_cast<std::int32_t>(v.size()));
    if (!v.empty()) out.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size()));
    return static_cast<bool>(out);
  }
  case Type::String:
    return write_string(out, std::get<std::string>(tag.value));
  case Type::List: {
    const auto& list = *std::get<std::shared_ptr<List>>(tag.value);
    Type elem = Type::End;
    if (!list.empty()) elem = list.front().type();
    out.put(static_cast<char>(static_cast<std::uint8_t>(elem)));
    write_be(out, static_cast<std::int32_t>(list.size()));
    for (const auto& e : list) {
      if (e.type() != elem) return false;
      if (!write_payload(out, e)) return false;
    }
    return static_cast<bool>(out);
  }
  case Type::Compound: {
    const auto& c = *std::get<std::shared_ptr<Compound>>(tag.value);
    for (const auto& [k, v] : c) {
      out.put(static_cast<char>(static_cast<std::uint8_t>(v.type())));
      if (!write_string(out, k)) return false;
      if (!write_payload(out, v)) return false;
    }
    out.put(static_cast<char>(0)); // End
    return static_cast<bool>(out);
  }
  case Type::IntArray: {
    const auto& v = std::get<std::vector<std::int32_t>>(tag.value);
    write_be(out, static_cast<std::int32_t>(v.size()));
    for (auto x : v) write_be(out, x);
    return static_cast<bool>(out);
  }
  case Type::LongArray: {
    const auto& v = std::get<std::vector<std::int64_t>>(tag.value);
    write_be(out, static_cast<std::int32_t>(v.size()));
    for (auto x : v) write_be(out, x);
    return static_cast<bool>(out);
  }
  default: return false;
  }
}

bool read_payload(std::istream& in, Type type, Tag& tag) {
  switch (type) {
  case Type::End: tag = Tag::end(); return true;
  case Type::Byte: { std::int8_t v; if (!read_be(in, v)) return false; tag = Tag::byte(v); return true; }
  case Type::Short: { std::int16_t v; if (!read_be(in, v)) return false; tag = Tag::short_(v); return true; }
  case Type::Int: { std::int32_t v; if (!read_be(in, v)) return false; tag = Tag::int_(v); return true; }
  case Type::Long: { std::int64_t v; if (!read_be(in, v)) return false; tag = Tag::long_(v); return true; }
  case Type::Float: { std::uint32_t bits; if (!read_be(in, bits)) return false; float f; std::memcpy(&f, &bits, sizeof(f)); tag = Tag{f}; return true; }
  case Type::Double: { std::uint64_t bits; if (!read_be(in, bits)) return false; double d; std::memcpy(&d, &bits, sizeof(d)); tag = Tag{d}; return true; }
  case Type::ByteArray: {
    std::int32_t len; if (!read_be(in, len) || len < 0) return false;
    std::vector<std::uint8_t> v(static_cast<std::size_t>(len));
    if (len > 0) in.read(reinterpret_cast<char*>(v.data()), len);
    tag = Tag{std::move(v)}; return static_cast<bool>(in);
  }
  case Type::String: { std::string s; if (!read_string(in, s)) return false; tag = Tag::string(std::move(s)); return true; }
  case Type::List: {
    int t = in.get(); if (t == EOF) return false;
    std::int32_t len; if (!read_be(in, len) || len < 0) return false;
    List list;
    list.reserve(static_cast<std::size_t>(len));
    for (std::int32_t i = 0; i < len; ++i) {
      Tag elem;
      if (!read_payload(in, static_cast<Type>(static_cast<std::uint8_t>(t)), elem)) return false;
      list.push_back(std::move(elem));
    }
    tag = Tag::list(std::move(list));
    return true;
  }
  case Type::Compound: {
    Compound c;
    while (true) {
      int t = in.get(); if (t == EOF) return false;
      auto childType = static_cast<Type>(static_cast<std::uint8_t>(t));
      if (childType == Type::End) break;
      std::string name;
      if (!read_string(in, name)) return false;
      Tag child;
      if (!read_payload(in, childType, child)) return false;
      c[std::move(name)] = std::move(child);
    }
    tag = Tag::compound(std::move(c));
    return true;
  }
  case Type::IntArray: {
    std::int32_t len; if (!read_be(in, len) || len < 0) return false;
    std::vector<std::int32_t> v; v.reserve(static_cast<std::size_t>(len));
    for (std::int32_t i = 0; i < len; ++i) { std::int32_t x; if (!read_be(in, x)) return false; v.push_back(x); }
    tag = Tag{std::move(v)}; return true;
  }
  case Type::LongArray: {
    std::int32_t len; if (!read_be(in, len) || len < 0) return false;
    std::vector<std::int64_t> v; v.reserve(static_cast<std::size_t>(len));
    for (std::int32_t i = 0; i < len; ++i) { std::int64_t x; if (!read_be(in, x)) return false; v.push_back(x); }
    tag = Tag{std::move(v)}; return true;
  }
  default: return false;
  }
}

} // namespace

void write_named(std::ostream& out, const NamedTag& named) {
  out.put(static_cast<char>(static_cast<std::uint8_t>(named.tag.type())));
  if (!write_string(out, named.name)) throw std::runtime_error("NBT name too long");
  if (!write_payload(out, named.tag)) throw std::runtime_error("NBT write failed");
}

std::optional<NamedTag> read_named(std::istream& in) {
  int t = in.get();
  if (t == EOF) return std::nullopt;
  auto type = static_cast<Type>(static_cast<std::uint8_t>(t));
  if (type == Type::End) return NamedTag{"", Tag::end()};
  std::string name;
  if (!read_string(in, name)) return std::nullopt;
  Tag tag;
  if (!read_payload(in, type, tag)) return std::nullopt;
  return NamedTag{std::move(name), std::move(tag)};
}

std::vector<std::uint8_t> write_named_bytes(const NamedTag& named) {
  std::ostringstream ss(std::ios::binary);
  write_named(ss, named);
  const auto s = ss.str();
  return std::vector<std::uint8_t>(s.begin(), s.end());
}

std::optional<NamedTag> read_named_bytes(const std::vector<std::uint8_t>& bytes) {
  std::string s(bytes.begin(), bytes.end());
  std::istringstream ss(s, std::ios::binary);
  return read_named(ss);
}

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
  case Type::Float: return std::get<float>(a.value) == std::get<float>(b.value);
  case Type::Double: return std::get<double>(a.value) == std::get<double>(b.value);
  case Type::ByteArray: return std::get<std::vector<std::uint8_t>>(a.value) == std::get<std::vector<std::uint8_t>>(b.value);
  case Type::String: return std::get<std::string>(a.value) == std::get<std::string>(b.value);
  case Type::List: {
    auto& x = *std::get<std::shared_ptr<List>>(a.value);
    auto& y = *std::get<std::shared_ptr<List>>(b.value);
    return x == y;
  }
  case Type::Compound: {
    auto& x = *std::get<std::shared_ptr<Compound>>(a.value);
    auto& y = *std::get<std::shared_ptr<Compound>>(b.value);
    return x == y;
  }
  case Type::IntArray: return std::get<std::vector<std::int32_t>>(a.value) == std::get<std::vector<std::int32_t>>(b.value);
  case Type::LongArray: return std::get<std::vector<std::int64_t>>(a.value) == std::get<std::vector<std::int64_t>>(b.value);
  }
  return false;
}

} // namespace facile::core::nbt
