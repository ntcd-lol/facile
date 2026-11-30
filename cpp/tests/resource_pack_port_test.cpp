#include "facile/client/resource_pack.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace facile::client::resource_pack;
using facile::core::json::parse;
using Json = facile::core::json::Value;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::cerr << "FAIL: " << msg << " (" << __LINE__ << ")\n"; ++failures; } } while(0)

static void test_pack_format_validation() {
  auto checkPack = [](const char* s) { return validate_pack_range(parse(s), 64); };

  auto r = checkPack(R"({"min_format":97})");
  CHECK(!r.ok && r.error.find("both min_format and max_format") != std::string::npos, "both min/max");

  r = checkPack(R"({"max_format":97})");
  CHECK(!r.ok, "max only");

  r = checkPack("{}");
  CHECK(!r.ok && r.error.find("missing format version") != std::string::npos, "missing version");

  r = checkPack(R"({"pack_format":34})");
  CHECK(r.ok && r.min == Format(34,0) && r.max == Format(34,0), "pack_format 34");

  r = checkPack(R"({"pack_format":97})");
  CHECK(!r.ok && r.error.find("newer than 64") != std::string::npos, "pack_format 97 too new");

  r = checkPack(R"({"min_format":98,"max_format":97})");
  CHECK(!r.ok && r.error.find("greater than max_format") != std::string::npos, "min>max");

  r = checkPack(R"({"min_format":[97,2],"max_format":[97,1]})");
  CHECK(!r.ok, "min>max minor");

  r = checkPack(R"({"min_format":97,"max_format":98,"supported_formats":[97,98]})");
  CHECK(!r.ok && r.error.find("deprecated") != std::string::npos, "deprecated supported_formats");

  r = checkPack(R"({"min_format":[97.1],"max_format":[97.1]})");
  CHECK(r.ok && r.min == Format(97,0) && r.max.first == 97 && r.max.second == static_cast<std::int64_t>(INT32_MAX), "decimal 97.1");

  r = checkPack(R"({"min_format":97.9,"max_format":98.5})");
  CHECK(r.ok && r.min == Format(97,0) && r.max == Format(98, static_cast<std::int64_t>(INT32_MAX)), "decimal trunc");

  r = checkPack(R"({"min_format":97,"max_format":98})");
  CHECK(r.ok && r.min == Format(97,0) && r.max == Format(98, static_cast<std::int64_t>(INT32_MAX)), "97-98");

  r = checkPack(R"({"min_format":[97,0],"max_format":[97,1]})");
  CHECK(r.ok && r.min == Format(97,0) && r.max == Format(97,1), "97.0-97.1");

  r = checkPack(R"({"min_format":97,"max_format":98,"pack_format":99})");
  CHECK(!r.ok && r.error.find("declared main format is 99") != std::string::npos, "main format out of range");

  r = checkPack(R"({"min_format":97,"max_format":98,"pack_format":98})");
  CHECK(r.ok, "pack_format in range");

  r = checkPack(R"({"min_format":34,"max_format":70})");
  CHECK(!r.ok && r.error.find("require a supported_formats") != std::string::npos, "needs supported_formats");

  r = checkPack(R"({"min_format":34,"max_format":70,"supported_formats":[35,64],"pack_format":35})");
  CHECK(!r.ok && r.error.find("mismatch") != std::string::npos, "supported min mismatch");

  r = checkPack(R"({"min_format":34,"max_format":70,"supported_formats":[34,60],"pack_format":35})");
  CHECK(!r.ok && r.error.find("mismatch") != std::string::npos, "supported max mismatch");

  r = checkPack(R"({"min_format":34,"max_format":70,"supported_formats":[34,64]})");
  CHECK(!r.ok && r.error.find("require a pack_format") != std::string::npos, "needs pack_format");

  r = checkPack(R"({"min_format":34,"max_format":70,"supported_formats":[34,64],"pack_format":33})");
  CHECK(!r.ok, "pack_format below range");

  r = checkPack(R"({"min_format":34,"max_format":70,"supported_formats":[34,64],"pack_format":34})");
  CHECK(r.ok, "legacy range ok");

  r = checkPack(R"({"min_format":10,"max_format":70,"supported_formats":[10,64],"pack_format":10})");
  CHECK(!r.ok && r.error.find("less than 15") != std::string::npos, "below 15");

  r = checkPack(R"({"supported_formats":[34,70],"pack_format":34})");
  CHECK(!r.ok && r.error.find("newer than 64") != std::string::npos, "old format above 64");

  r = checkPack(R"({"supported_formats":[34,60]})");
  CHECK(!r.ok && r.error.find("require a pack_format") != std::string::npos, "old missing pack_format");

  r = checkPack(R"({"supported_formats":[34,60],"pack_format":40})");
  CHECK(r.ok && r.min == Format(34,0) && r.max == Format(60,0), "old format ok");

  r = checkPack(R"({"supported_formats":{"min_inclusive":34,"max_inclusive":60},"pack_format":40})");
  CHECK(r.ok, "old format object");

  r = checkPack(R"({"supported_formats":[60,34],"pack_format":40})");
  CHECK(!r.ok, "old inverted");

  // Unknown compatibility for refused metadata
  CHECK(compatibility(parse(R"({"pack":{"pack_format":97}})")) == Compat::Unknown, "unknown 97");
  CHECK(compatibility(parse(R"({"pack":{"min_format":97,"max_format":98,"pack_format":99}})")) == Compat::Unknown, "unknown bad range");
}

static void test_compatibility_ranges() {
  CHECK(compatible(parse(R"({"pack":{"min_format":97,"max_format":98}})")), "97-98 compatible");
  CHECK(compatible(parse(R"({"pack":{"min_format":[97,0],"max_format":[97,1]}})")), "97.0-97.1 compatible");
  CHECK(!compatible(parse(R"({"pack":{"min_format":[97,2],"max_format":99}})")), "97.2 too new");
  CHECK(!compatible(parse(R"({"pack":{"pack_format":34}})")), "34 too old");
  auto c = component(parse(R"(["a",{"text":"b","color":"red"}])"));
  CHECK(c.plain() == "ab", "component plain");
}

static void test_parse_meta() {
  auto meta = first_json(R"({"pack":{"description":"d","pack_format":97}}
// Signed by the pack's author)");
  CHECK(meta.has_value(), "comment after meta");
  CHECK(!first_json("not json").has_value(), "bad json");
  // BOM
  std::string bom = std::string("\xEF\xBB\xBF", 3) + R"({"pack":{"description":"d","pack_format":97}})";
  CHECK(parse_meta(bom).has_value(), "bom ok");
  CHECK(parse_meta(bom.substr(3)).has_value(), "no bom ok");
  CHECK(!parse_meta(std::string("\xEF\xBB", 2) + bom.substr(3)).has_value(), "partial bom bad");
}

static void test_stays_inside_and_overlays_filters() {
  CHECK(!stays_inside(".."), "dotdot");
  CHECK(!stays_inside("../outside"), "escape");
  CHECK(!stays_inside("/etc"), "absolute");
  CHECK(!stays_inside("a//b"), "empty part");
  CHECK(!stays_inside("C:"), "colon");
  CHECK(stays_inside("ok_1.21-x"), "ok");

  auto meta = parse(R"({"overlays":{"entries":[
    {"formats":[90,96],"directory":"old"},
    {"formats":{"min_inclusive":97,"max_inclusive":97},"directory":"new"},
    {"min_format":97,"max_format":[97,5],"directory":"also"},
    {"formats":50,"directory":"no"}]}})");
  auto ov = overlays_of(meta);
  CHECK(ov.size() == 2 && ov[0] == "new" && ov[1] == "also", "overlay applies");

  auto meta2 = parse(R"({"overlays":{"entries":[
    {"formats":97,"directory":".."},
    {"formats":97,"directory":"../outside"},
    {"formats":97,"directory":"/etc"},
    {"formats":97,"directory":"a/b"},
    {"formats":97,"directory":"C:"},
    {"formats":97,"directory":"ok_1.21-x"}]}})");
  auto ov2 = overlays_of(meta2);
  CHECK(ov2.size() == 1 && ov2[0] == "ok_1.21-x", "overlay dir validation");

  auto fmeta = parse(R"({"filter":{"block":[{"path":"textures/block/dirt\\.png"}]}})");
  auto filters = filter_of(fmeta);
  CHECK(filters.size() == 1, "one filter");
  CHECK(filters[0].blocks("assets/minecraft/textures/block/dirt.png"), "filter blocks");
  CHECK(!filters[0].blocks("assets/minecraft/textures/block/stone.png"), "filter passes stone");
}

static void test_merge() {
  auto mk = merge_kind("assets/minecraft/lang/en_us.json");
  CHECK(mk && *mk == MergeKind::Lang, "merge kind lang");
  CHECK(merge_kind("assets/minecraft/sounds.json") && *merge_kind("assets/minecraft/sounds.json") == MergeKind::Sounds, "merge kind sounds");
  CHECK(merge_kind("assets/minecraft/font/default.json") && *merge_kind("assets/minecraft/font/default.json") == MergeKind::Font, "merge kind font");
  CHECK(!merge_kind("assets/minecraft/font/unifont.zip").has_value(), "not json font");
  CHECK(merge_kind("assets/minecraft/atlases/blocks.json") && *merge_kind("assets/minecraft/atlases/blocks.json") == MergeKind::Atlas, "merge kind atlas");
  CHECK(merge_kind("assets/minecraft/blockstates/oak_fence_gate.json") && *merge_kind("assets/minecraft/blockstates/oak_fence_gate.json") == MergeKind::BlockStates, "merge kind blockstates");
  CHECK(!merge_kind("assets/minecraft/models/block/stone.json").has_value(), "model not merge");

  auto lang = merge(MergeKind::Lang, {parse(R"({"a":"vanilla a","b":"vanilla b"})"), parse(R"({"b":"pack b"})")});
  CHECK(lang && (*lang)["a"].as_string() && *(*lang)["a"].as_string() == "vanilla a", "lang a");
  CHECK(lang && (*lang)["b"].as_string() && *(*lang)["b"].as_string() == "pack b", "lang b override");

  auto sounds = merge(MergeKind::Sounds, {
    parse(R"({"x":{"subtitle":"s.x","sounds":["v1"]},"y":{"sounds":["v2"]}})"),
    parse(R"({"x":{"sounds":["p1"]},"y":{"replace":true,"subtitle":"s.y","sounds":["p2"]}})")
  });
  CHECK(sounds, "sounds merged");
  if (sounds) {
    auto* xSounds = (*sounds)["x"]["sounds"].as_array();
    auto* ySounds = (*sounds)["y"]["sounds"].as_array();
    CHECK(xSounds && xSounds->size() == 2, "x sounds appended");
    CHECK(ySounds && ySounds->size() == 1 && (*ySounds)[0].as_string() && *(*ySounds)[0].as_string() == "p2", "y replaced");
    CHECK((*sounds)["y"]["subtitle"].as_string() && *(*sounds)["y"]["subtitle"].as_string() == "s.y", "y subtitle");
  }

  auto font = merge(MergeKind::Font, {parse(R"({"providers":[1,2]})"), parse(R"({"providers":[3]})")});
  CHECK(font && (*font)["providers"].as_array() && (*font)["providers"].as_array()->size() == 3, "font merged");
  if (font) {
    auto* p = (*font)["providers"].as_array();
    CHECK((*p)[0].as_i64() == 3 && (*p)[1].as_i64() == 1 && (*p)[2].as_i64() == 2, "font order");
  }

  auto atlas = merge(MergeKind::Atlas, {parse(R"({"sources":[1]})"), parse(R"({"sources":[2]})")});
  CHECK(atlas && (*atlas)["sources"].as_array() && (*atlas)["sources"].as_array()->size() == 2, "atlas merged");

  auto gate = merge(MergeKind::BlockStates, {
    parse(R"({"variants":{"":{"model":"v"}}})"),
    parse(R"({"variants":{"powered=true":{"model":"p"}}})")
  });
  CHECK(gate && (*gate)[std::string(kBlockstateLayers)].is_array(), "blockstates layered");
  if (gate) {
    auto* arr = (*gate)[std::string(kBlockstateLayers)].as_array();
    CHECK(arr && arr->size() == 2, "two layers");
  }
  auto alone = merge(MergeKind::BlockStates, {parse(R"({"variants":{"":{"model":"p"}}})")});
  CHECK(alone && (*alone)["variants"].is_object(), "single blockstate unchanged");
}

static void test_selection_model() {
  const std::string server = "server/00000000000000000000000000000001/hash.zip";
  std::vector<Selectable> available = {
    Selectable::optional_pack("file/Mine", true),
    Selectable::downloaded(server, true),
    Selectable::vanilla(),
  };
  auto model = SelectionModel::create(available, {"file/Mine"});
  CHECK(model.selected.size() == 3, "selected size");
  CHECK(model.selected[0].id == server, "server first");
  CHECK(model.selected[1].id == "file/Mine", "mine second");
  CHECK(model.selected[2].id == "vanilla", "vanilla last");
  CHECK(!model.can_unselect(true, 0), "server not unselectable");
  CHECK(!model.can_move_up(true, 1), "cannot move past fixed server");
  auto committed = model.commit();
  CHECK(committed.size() == 2 && committed[0] == "vanilla" && committed[1] == "file/Mine", "commit excludes server");
  CHECK(is_downloaded_pack_id(server), "is downloaded");
  CHECK(!is_downloaded_pack_id("file/Mine"), "not downloaded");

  // enable/clear
  std::vector<Selectable> all = {Selectable::optional_pack("file/A", true), Selectable::vanilla()};
  CHECK(able_to_clear_any_pack(all, {"vanilla", "file/A"}), "can clear");
  CHECK(!able_to_clear_any_pack(all, {"vanilla"}), "cannot clear only vanilla");
}

static void test_unpack_budget() {
  CHECK(unpack_budget(0) == (64ull << 20), "min budget");
  CHECK(unpack_budget(1ull << 20) == (64ull << 20), "small clamps to min");
  CHECK(unpack_budget(100ull << 20) == (1600ull << 20), "16x");
  CHECK(unpack_budget(1ull << 30) == (8ull << 30), "max clamp");
}

int main() {
  test_pack_format_validation();
  test_compatibility_ranges();
  test_parse_meta();
  test_stays_inside_and_overlays_filters();
  test_merge();
  test_selection_model();
  test_unpack_budget();
  if (failures == 0) { std::cout << "ok\n"; return 0; }
  std::cerr << failures << " failures\n";
  return 1;
}
