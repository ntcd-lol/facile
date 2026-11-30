#include "facile/core/nbt.hpp"

#include <iostream>

int main() {
  using namespace facile::core::nbt;
  NamedTag root;
  root.name = "root";
  auto c = Tag::compound();
  (*c.as_compound())["name"] = Tag::string("facile");
  (*c.as_compound())["ver"] = Tag::int_(777);
  auto list = Tag::list();
  list.as_list()->push_back(Tag::byte(1));
  list.as_list()->push_back(Tag::byte(2));
  (*c.as_compound())["bytes"] = list;
  root.tag = c;

  auto bytes = write_named_bytes(root);
  auto back = read_named_bytes(bytes);
  if (!back) { std::cerr << "read failed\n"; return 1; }
  if (back->name != "root") { std::cerr << "name mismatch\n"; return 1; }
  auto got = back->tag.get("ver");
  if (!got || got->type() != Type::Int || std::get<std::int32_t>(got->value) != 777) {
    std::cerr << "ver mismatch\n"; return 1;
  }
  auto bl = back->tag.get("bytes");
  if (!bl || !bl->as_list() || bl->as_list()->size() != 2) { std::cerr << "list mismatch\n"; return 1; }
  std::cout << "ok\n";
  return 0;
}
