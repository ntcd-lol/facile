#include "facile/client/model_library.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace facile::client::model_library;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::cerr << "FAIL: " << msg << " (" << __LINE__ << ")\n"; ++failures; } } while(0)

int main() {
  auto root = fs::temp_directory_path() / ("facile-model-lib-" + std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  std::error_code ec;
  fs::remove_all(root, ec);
  auto inside = root / "content";
  fs::create_directories(inside / "assets/m/models");
  {
    std::ofstream f(inside / "assets/m/models/a.mtl", std::ios::binary);
    f << "newmtl a";
  }
  {
    std::ofstream f(root / "secret.mtl", std::ios::binary);
    f << "newmtl secret";
  }

  auto got = read_asset_text(inside, "m:models/a.mtl");
  CHECK(got.has_value() && *got == "newmtl a", "valid read");

  for (const char* escape : {
           "../..:secret.mtl",
           "..:../secret.mtl",
           "m:../../../secret.mtl",
           "m:models/./a.mtl",
           "M:models/a.mtl",
           ":models/a.mtl",
       }) {
    auto r = read_asset_text(inside, escape);
    CHECK(!r.has_value(), std::string("escape blocked: ") + escape);
  }

  CHECK(is_valid_asset_location("minecraft:block/stone.json"), "valid location");
  CHECK(!is_valid_asset_location("minecraft:block/../secret"), "no dotdot");
  CHECK(!is_valid_asset_location("minecraft:block/./x"), "no dot");
  CHECK(!is_valid_asset_location("Mine:block/stone"), "no uppercase ns");

  fs::remove_all(root, ec);
  if (failures == 0) { std::cout << "ok\n"; return 0; }
  std::cerr << failures << " failures\n";
  return 1;
}
