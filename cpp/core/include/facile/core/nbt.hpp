#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace facile::core::nbt {

// Tag ids match Java Edition's NBT constants.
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

// A compound keeps deterministic key order (Rust uses BTreeMap<JavaString, Tag>).
// Keys are UTF-8/WTF-8; modified UTF-8 on the wire is decoded losslessly.
using Compound = std::map<std::string, Tag>;
using List = std::vector<Tag>;

// NBT value tree. Float and double are stored as C++ values; their IEEE bits
// are preserved when writing the network form, while the disk writer
// canonicalizes NaNs (DataOutputStream.writeFloat / writeDouble). Reading, as
// vanilla's valueOf factories do, normalizes negative zero to positive zero.
struct Tag {
  using Storage = std::variant<std::monostate,               // End
                               std::int8_t,                  // Byte
                               std::int16_t,                 // Short
                               std::int32_t,                 // Int
                               std::int64_t,                 // Long
                               float,                        // Float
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
  [[nodiscard]] static Tag float_(float v) { return Tag{v}; }
  [[nodiscard]] static Tag double_(double v) { return Tag{v}; }
  [[nodiscard]] static Tag byte_array(std::vector<std::uint8_t> v) { return Tag{std::move(v)}; }
  [[nodiscard]] static Tag string(std::string v) { return Tag{std::move(v)}; }
  [[nodiscard]] static Tag list(List v = {}) { return Tag{std::make_shared<List>(std::move(v))}; }
  [[nodiscard]] static Tag compound(Compound v = {}) {
    return Tag{std::make_shared<Compound>(std::move(v))};
  }
  [[nodiscard]] static Tag int_array(std::vector<std::int32_t> v) { return Tag{std::move(v)}; }
  [[nodiscard]] static Tag long_array(std::vector<std::int64_t> v) { return Tag{std::move(v)}; }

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

// NbtAccounter caps, ported from horizon-world nbt::Limits.
struct Limits {
  std::size_t max_bytes = 64u * 1024u * 1024u;
  std::size_t max_nodes = 1'000'000u;
  std::size_t max_depth = 512u;

  // Trusted per-state block tables: a row per block state, which content mods
  // grow past the default node cap.
  [[nodiscard]] static Limits tables();
  // Chunks, entities, POI and world .dat files: vanilla reads them with
  // NbtAccounter.unlimitedHeap(), so only the byte cap guards the data.
  [[nodiscard]] static Limits saved();
  // Structure templates.
  [[nodiscard]] static Limits templates();
};

struct Error {
  std::size_t offset = 0;
  std::string reason;
};

// ---- Legacy stream API (uncompressed file root, default limits) -------------
// write_named throws std::runtime_error on failure; reads return nullopt.

void write_named(std::ostream& out, const NamedTag& named);
std::optional<NamedTag> read_named(std::istream& in);
std::vector<std::uint8_t> write_named_bytes(const NamedTag& named);
std::optional<NamedTag> read_named_bytes(const std::vector<std::uint8_t>& bytes);

// ---- File root: type, modified-UTF name, payload ---------------------------

[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_named(
    const NamedTag& named, const Limits& limits = Limits{}, Error* error = nullptr);
[[nodiscard]] std::optional<NamedTag> read_named(
    std::span<const std::uint8_t> bytes, const Limits& limits = Limits{},
    Error* error = nullptr);
[[nodiscard]] std::optional<NamedTag> read_named_bytes(
    std::span<const std::uint8_t> bytes, const Limits& limits = Limits{},
    Error* error = nullptr);

// ---- Network root: type and payload, without the file name field -----------

[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_network(
    const Tag& tag, const Limits& limits = Limits{}, Error* error = nullptr);
[[nodiscard]] std::optional<Tag> read_network(
    std::span<const std::uint8_t> bytes, const Limits& limits = Limits{},
    Error* error = nullptr);

// ---- SNBT (TagParser) ------------------------------------------------------

// Parses compounds, lists, typed arrays, quoted and bare strings, booleans and
// suffixed numbers. `used`, if given, receives the bytes consumed.
[[nodiscard]] std::optional<Tag> parse_snbt(
    std::string_view text, std::size_t* used = nullptr, std::string* error = nullptr);

// NbtUtils.compareNbt(expected, actual, true).
[[nodiscard]] bool compare_nbt(const Tag& expected, const Tag* actual);

// ---- Java modified UTF-8 ---------------------------------------------------

// Decodes DataInput.readUTF bytes to UTF-8/WTF-8, accepting its overlong
// sequences and unpaired surrogates.
[[nodiscard]] std::optional<std::string> decode_modified_utf8(
    std::span<const std::uint8_t> bytes);
// Encodes UTF-8/WTF-8 to DataOutput.writeUTF bytes (no length prefix).
[[nodiscard]] std::optional<std::vector<std::uint8_t>> encode_modified_utf8(
    std::string_view utf8);

} // namespace facile::core::nbt
