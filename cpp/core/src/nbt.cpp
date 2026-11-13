#include "facile/core/nbt.hpp"

namespace facile::core::nbt {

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

} // namespace facile::core::nbt
