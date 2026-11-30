#pragma once

#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace facile::core {

// Fx hash (rustc FxHasher), ported from horizon-core fast_hash.rs.
class FxHasher {
public:
  FxHasher() = default;
  void add(std::uint64_t word) { hash_ = (hash_ + word) * kSeed; }

  void write(const unsigned char* bytes, std::size_t len) {
    std::size_t i = 0;
    while (i + 8 <= len) { add(read_le64(bytes + i)); i += 8; }
    if (i < len) {
      std::uint64_t word = 0;
      for (std::size_t k = 0; i + k < len; ++k) word |= static_cast<std::uint64_t>(bytes[i + k]) << (k * 8);
      add(word);
    }
  }
  void write_u8(std::uint8_t v) { add(v); }
  void write_u16(std::uint16_t v) { add(v); }
  void write_u32(std::uint32_t v) { add(v); }
  void write_u64(std::uint64_t v) { add(v); }
  void write_i32(std::int32_t v) { add(static_cast<std::uint64_t>(static_cast<std::uint32_t>(v))); }
  void write_i64(std::int64_t v) { add(static_cast<std::uint64_t>(v)); }

  [[nodiscard]] std::uint64_t finish() const { return (hash_ << 26) | (hash_ >> (64 - 26)); } // rotate_left(26)

  static constexpr std::uint64_t kSeed = 0xf1357aea2e62a9c5ULL;
private:
  [[nodiscard]] static std::uint64_t read_le64(const unsigned char* p) {
    std::uint64_t w = 0;
    for (int k = 0; k < 8; ++k) w |= static_cast<std::uint64_t>(p[k]) << (k * 8);
    return w;
  }
  std::uint64_t hash_ = 0;
};

struct FxBuild {
  template <class T> std::size_t operator()(const T& v) const { FxHasher h; hash_into(h, v); return h.finish(); }
  // Helpers
  static void hash_into(FxHasher& h, std::uint32_t v) { h.write_u32(v); }
  static void hash_into(FxHasher& h, std::int32_t v) { h.write_i32(v); }
  static void hash_into(FxHasher& h, std::uint64_t v) { h.write_u64(v); }
  static void hash_into(FxHasher& h, std::int64_t v) { h.write_i64(v); }
};

template <class K, class V> using FxHashMap = std::unordered_map<K, V, FxBuild>;
template <class K> using FxHashSet = std::unordered_set<K, FxBuild>;

} // namespace facile::core
