#pragma once

#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace facile::core::nbt {

enum class Type : std::uint8_t {
  End = 0,
  Byte = 1,
  Short = 2,
  Int = 3,
  Long = 4,
  Float = 5,
  Double = 6,
  ByteArray = 7,
  String = 8,
  List = 9,
  Compound = 10,
  IntArray = 11,
  LongArray = 12,
};

struct Tag;

using Compound = std::map<std::string, Tag>;
using List = std::vector<Tag>;

// Bootstrap NBT model (UTF-8 string keys/values for now; Java UTF-16 lossless strings TODO).
struct Tag {
  using Storage = std::variant<std::monostate,               // End
                               std::int8_t,                  // Byte
                               std::int16_t,                 // Short
                               std::int32_t,                 // Int
                               std::int64_t,                 // Long
                               float,                        // Float (TODO: preserve bits/canonicalization rules)
                               double,                       // Double
                               std::vector<std::uint8_t>,    // ByteArray
                               std::string,                  // String
                               std::shared_ptr<List>,        // List
                               std::shared_ptr<Compound>,    // Compound
                               std::vector<std::int32_t>,    // IntArray
                               std::vector<std::int64_t>>;   // LongArray

  Storage value{};

  Tag() = default;
  explicit Tag(Storage v) : value(std::move(v)) {}

  friend bool operator==(const Tag& a, const Tag& b);

  [[nodiscard]] Type type() const;
  [[nodiscard]] bool is_end() const { return std::holds_alternative<std::monostate>(value); }

  [[nodiscard]] static Tag end() { return Tag{}; }
  [[nodiscard]] static Tag byte(std::int8_t v) { return Tag{v}; }
  [[nodiscard]] static Tag short_(std::int16_t v) { return Tag{v}; }
  [[nodiscard]] static Tag int_(std::int32_t v) { return Tag{v}; }
  [[nodiscard]] static Tag long_(std::int64_t v) { return Tag{v}; }
  [[nodiscard]] static Tag string(std::string v) { return Tag{std::move(v)}; }
  [[nodiscard]] static Tag compound(Compound v = {}) { return Tag{std::make_shared<Compound>(std::move(v))}; }
  [[nodiscard]] static Tag list(List v = {}) { return Tag{std::make_shared<List>(std::move(v))}; }

  [[nodiscard]] const Compound* as_compound() const;
  [[nodiscard]] Compound* as_compound();
  [[nodiscard]] const List* as_list() const;
  [[nodiscard]] List* as_list();
  [[nodiscard]] const Tag* get(const std::string& key) const;
  [[nodiscard]] Tag* get(const std::string& key);
};

struct NamedTag {
  std::string name;
  Tag tag;
};

// Bootstrap binary NBT IO (big-endian, uncompressed). Full Java string/NaN/canonicalization parity TODO.
void write_named(std::ostream& out, const NamedTag& named);
std::optional<NamedTag> read_named(std::istream& in);
std::vector<std::uint8_t> write_named_bytes(const NamedTag& named);
std::optional<NamedTag> read_named_bytes(const std::vector<std::uint8_t>& bytes);

} // namespace facile::core::nbt
