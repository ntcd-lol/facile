#pragma once

#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include "facile/core/nbt.hpp"

namespace facile::world {

// Vanilla block state name + properties, ported from horizon-world chunk.rs BlockState.
struct BlockState {
  std::string name;
  std::map<std::string, std::string> properties;

  friend bool operator==(const BlockState&, const BlockState&) = default;

  [[nodiscard]] facile::core::nbt::Tag to_nbt() const {
    using namespace facile::core::nbt;
    Compound map;
    map["id"] = Tag::string(name);
    if (!properties.empty()) {
      Compound props;
      for (const auto& [k, v] : properties) props[k] = Tag::string(v);
      map["properties"] = Tag::compound(std::move(props));
    }
    return Tag::compound(std::move(map));
  }

  [[nodiscard]] static BlockState from_nbt(const facile::core::nbt::Tag& tag) {
    using namespace facile::core::nbt;
    // String-only form.
    if (tag.type() == Type::String) {
      if (auto* s = std::get_if<std::string>(&tag.value)) return BlockState{*s, {}};
    }
    // Compound form: id + optional properties.
    std::string name;
    if (const Tag* id = tag.get("id")) {
      if (id->type() != Type::String) throw std::invalid_argument("block state is missing id");
      name = std::get<std::string>(id->value);
    } else throw std::invalid_argument("block state is missing id");
    std::map<std::string, std::string> props;
    if (const Tag* p = tag.get("properties")) {
      auto* c = p->as_compound();
      if (!c) throw std::invalid_argument("block properties are not a compound");
      for (const auto& [k, v] : *c) {
        if (v.type() != Type::String) throw std::invalid_argument("block property is not a string");
        props[k] = std::get<std::string>(v.value);
      }
    }
    return BlockState{name, props};
  }
};

} // namespace facile::world
