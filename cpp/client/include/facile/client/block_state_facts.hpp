#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facile::client::block_state_facts {

// Deterministic data model ported from horizon-client-render/src/block_states.rs.
// Full BlockStates construction depends on runtime registries/resources; this module
// ports the deterministic facts/texture-lookup logic.

struct BlockStateFacts {
  std::string name;
  bool air = false;
  bool invisible = false;
  bool waterlogged = false;
  std::uint8_t emission = 0;
  std::vector<std::array<double, 6>> outline; // [min_x,min_y,min_z,max_x,max_y,max_z]
  std::optional<std::uint32_t> map_color; // 0xRRGGBB
  bool collides = false;
};

struct SpriteRef {
  std::uint32_t array = 0;
  std::uint32_t layer = 0;
  bool operator==(const SpriteRef&) const = default;
};

class TextureLookup {
 public:
  TextureLookup() = default;
  TextureLookup(std::unordered_map<std::uint32_t, std::string> textures, std::uint32_t split)
      : textures_(std::move(textures)), split_(split == 0 ? 1 : split) {}

  [[nodiscard]] std::uint32_t split() const { return split_; }

  [[nodiscard]] std::optional<std::string_view> texture(SpriteRef sprite) const {
    // faithful to Rust: array*split + layer, checked_mul/checked_add
    std::uint64_t base = static_cast<std::uint64_t>(sprite.array) * static_cast<std::uint64_t>(split_);
    std::uint64_t idx64 = base + static_cast<std::uint64_t>(sprite.layer);
    if (idx64 > 0xFFFFFFFFu) return std::nullopt;
    auto it = textures_.find(static_cast<std::uint32_t>(idx64));
    if (it == textures_.end()) return std::nullopt;
    return std::string_view(it->second);
  }

  static std::string normalize_texture_name(std::string_view name) {
    constexpr std::string_view prefix = "minecraft:";
    if (name.size() >= prefix.size() && name.substr(0, prefix.size()) == prefix) {
      return std::string(name.substr(prefix.size()));
    }
    return std::string(name);
  }

 private:
  std::unordered_map<std::uint32_t, std::string> textures_;
  std::uint32_t split_ = 1;
};

} // namespace facile::client::block_state_facts
