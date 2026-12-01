#include "facile/world/level_save.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

using facile::core::nbt::Compound;
using facile::core::nbt::List;
using facile::core::nbt::Tag;
using facile::world::save::DatIssueKind;
using facile::world::save::Level;
using facile::world::save::PlayerItem;
using facile::world::save::RecipeBook;
using facile::world::save::SavedEffect;
using facile::world::save::Uuid;
using facile::world::save::WorldGen;
using facile::world::save::WorldPreset;

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return static_cast<int>(getpid());
#endif
}

std::filesystem::path scratch(const std::string& name) {
  std::filesystem::path root = std::filesystem::temp_directory_path() /
                               ("facile-world-save-" + std::to_string(process_id()));
  std::filesystem::path dir = root / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir);
  return dir;
}

const Tag* get(const Tag& tag, const std::string& key) { return tag.get(key); }

bool is_int(const Tag* tag, std::int32_t v) {
  return tag && tag->type() == facile::core::nbt::Type::Int && std::get<std::int32_t>(tag->value) == v;
}
bool is_byte(const Tag* tag, std::int32_t v) {
  return tag && tag->type() == facile::core::nbt::Type::Byte && std::get<std::int8_t>(tag->value) == v;
}
bool is_long(const Tag* tag, std::int64_t v) {
  return tag && tag->type() == facile::core::nbt::Type::Long && std::get<std::int64_t>(tag->value) == v;
}
bool is_string(const Tag* tag, const std::string& v) {
  return tag && tag->type() == facile::core::nbt::Type::String && std::get<std::string>(tag->value) == v;
}

void test_uuid() {
  Uuid u{{0x01234567, -0x76543211, 0x01234567, -0x76543211}};
  std::string text = facile::world::save::uuid_text(u);
  check(text == "01234567-89ab-cdef-0123-456789abcdef", "uuid_text format");
  auto parsed = facile::world::save::uuid_from_text(text);
  check(parsed.has_value() && *parsed == u, "uuid round trip");
  std::string undashed = "0123456789abcdef0123456789abcdef";
  check(facile::world::save::uuid_from_text(undashed) == parsed, "uuid without dashes");
  check(!facile::world::save::uuid_from_text(""), "empty uuid rejected");
  check(!facile::world::save::uuid_from_text("+0000001-0000-0000-0000-000000000000"), "plus rejected");
  check(!facile::world::save::uuid_from_text("00000000-0000-0000-0000-00000000000g"), "non-hex rejected");
  check(!facile::world::save::uuid_from_text("0123456789abcdef0123456789abcdef00"), "too long rejected");
  check(!facile::world::save::uuid_from_text("0123456789abcdef0123456789abcde"), "too short rejected");

  auto tag = facile::world::save::uuid_tag(u);
  check(facile::world::save::uuid_from_tag(&tag) == parsed, "uuid from int array tag");
  auto s = Tag::string(text);
  check(facile::world::save::uuid_from_tag(&s) == parsed, "uuid from string tag");
  check(!facile::world::save::uuid_from_tag(nullptr), "null uuid tag");

  auto a = facile::world::save::random_uuid();
  auto b = facile::world::save::random_uuid();
  check(!(a == b), "random uuids are distinct");
  // Version 4 and variant 10xx bits (word1 low nibble 4, word2 top 2 bits 10).
  check(((static_cast<std::uint32_t>(a.words[1]) >> 12) & 0xF) == 4, "version 4 uuid");
  check(((static_cast<std::uint32_t>(a.words[2]) >> 30) & 0x3) == 2, "variant uuid");

  facile::core::LegacyRandom r1(1234);
  facile::core::LegacyRandom r2(1234);
  auto i1 = facile::world::save::insecure_uuid(r1);
  auto i2 = facile::world::save::insecure_uuid(r2);
  check(i1 == i2, "insecure uuid deterministic for same random");
}

void test_dat_io() {
  auto dir = scratch("dat");
  Compound c;
  c["Name"] = Tag::string("x");
  c["n"] = Tag::int_(7);
  Tag tag = Tag::compound(std::move(c));
  auto path = dir / "level.dat";

  facile::world::save::write_dat(path, tag);
  check(std::filesystem::exists(path), "level.dat written");
  check(!std::filesystem::exists(dir / "level.dat_new"), "temp removed");
  auto read = facile::world::save::read_dat(path);
  check(read && *read == tag, "gzip dat round trip");

  // second write keeps .dat_old
  facile::world::save::write_dat(path, Tag::compound(Compound{{"Name", Tag::string("y")}}));
  check(std::filesystem::exists(dir / "level.dat_old"), "dat_old kept");
  check(facile::world::save::read_dat(path).has_value(), "still reads");

  // plain (uncompressed) NBT reads too
  {
    auto raw = facile::core::nbt::write_named(facile::core::nbt::NamedTag{"", tag}, {});
    std::ofstream out(dir / "plain.dat", std::ios::binary);
    out.write(reinterpret_cast<const char*>(raw->data()), static_cast<std::streamsize>(raw->size()));
  }
  check(facile::world::save::read_dat(dir / "plain.dat").has_value(), "plain nbt dat reads");

  // missing file
  check(!facile::world::save::read_dat(dir / "nope.dat"), "missing dat nullopt");
  auto issue = facile::world::save::level_dat_issue(dir / "no-such-world", false);
  check(issue && issue->kind == DatIssueKind::Missing, "missing level.dat issue");
}

void test_saved_data() {
  auto dir = scratch("saved");
  Compound c;
  c["a"] = Tag::int_(1);
  facile::world::save::write_saved_data(dir, "weather", Tag::compound(std::move(c)));
  auto path = facile::world::save::saved_data_path(dir, "weather");
  check(path == dir / "data" / "minecraft" / "weather.dat", "saved data path");
  auto root = facile::world::save::read_dat(path);
  check(root && is_int(root->get("DataVersion"), facile::world::save::kDataVersion), "saved DataVersion");
  auto data = facile::world::save::read_saved_data(dir, "weather");
  check(data && is_int(data->get("a"), 1), "saved data read");
  check(!facile::world::save::read_saved_data(dir, "nope"), "missing saved data");
}

void test_session_lock() {
  auto dir = scratch("lock");
  std::string error;
  auto lock = facile::world::save::SessionLock::acquire(dir, &error);
  check(lock.has_value(), "session lock acquired");
  check(std::filesystem::exists(dir / "session.lock"), "session.lock file");
  {
    std::ifstream f(dir / "session.lock", std::ios::binary);
    char buf[2] = {0, 0};
    f.read(buf, 2);
    check(f.gcount() == 2 && static_cast<unsigned char>(buf[0]) == 0x26 &&
              static_cast<unsigned char>(buf[1]) == 0x03,
          "snowman UTF-16BE body");
  }
  check(facile::world::save::SessionLock::is_locked(dir), "is_locked while held");
  auto second = facile::world::save::SessionLock::acquire(dir, &error);
  check(!second.has_value(), "second acquire fails while held");
  lock.reset();
  check(!facile::world::save::SessionLock::is_locked(dir), "not locked after release");
  check(facile::world::save::SessionLock::acquire(dir, &error).has_value(), "reacquire after release");
}

void test_world_presets() {
  using facile::world::save::world_preset_from_id;
  using facile::world::save::world_preset_id;
  check(world_preset_id(WorldPreset::Normal) == "minecraft:normal", "normal id");
  check(world_preset_id(WorldPreset::Flat) == "minecraft:flat", "flat id");
  check(world_preset_id(WorldPreset::LargeBiomes) == "minecraft:large_biomes", "large id");
  check(world_preset_id(WorldPreset::Amplified) == "minecraft:amplified", "amplified id");
  check(world_preset_id(WorldPreset::SingleBiomeSurface) == "minecraft:single_biome_surface", "single id");
  check(world_preset_id(WorldPreset::Debug) == "minecraft:debug_all_block_states", "debug id");
  check(world_preset_from_id("minecraft:flat") == WorldPreset::Flat, "flat from id");
  check(!world_preset_from_id("minecraft:nope"), "unknown preset");
  check(facile::world::save::world_preset_next(WorldPreset::Normal) == WorldPreset::Flat, "next");
  check(facile::world::save::world_preset_next(WorldPreset::SingleBiomeSurface) == WorldPreset::Normal, "next wraps");
  check(facile::world::save::world_preset_prev(WorldPreset::Normal) == WorldPreset::SingleBiomeSurface, "prev wraps");
  check(!facile::world::save::kWorldPresets.empty(), "presets");

  // round trip through world_gen_settings.dat
  for (WorldPreset p : {WorldPreset::Normal, WorldPreset::Flat, WorldPreset::LargeBiomes,
                        WorldPreset::Amplified, WorldPreset::SingleBiomeSurface, WorldPreset::Debug}) {
    auto dir = scratch(std::string("worldgen-") + std::to_string(static_cast<int>(p)));
    WorldGen options;
    options.preset = p;
    options.structures = false;
    options.bonus_chest = true;
    facile::world::save::write_world_gen_settings(dir, 12345, options);
    auto settings = facile::world::save::world_gen_settings(dir);
    check(settings.has_value(), "world_gen_settings written");
    check(is_long(settings->get("seed"), 12345), "seed");
    check(is_byte(settings->get("generate_structures"), 0), "structures off");
    check(is_byte(settings->get("bonus_chest"), 1), "bonus chest");
    check(settings->get("dimensions") != nullptr, "dimensions");
    auto read = facile::world::save::read_world_gen(dir);
    check(read.has_value() && read->preset == p && !read->structures && read->bonus_chest,
          "WorldGen read round trip preset " + std::to_string(static_cast<int>(p)));
  }
}

void test_game_rules() {
  check(facile::world::save::kGameRules.size() == 58, "58 game rules");
  check(facile::world::save::default_game_rule("keep_inventory") == 0, "keep_inventory default");
  check(facile::world::save::default_game_rule("random_tick_speed") == 3, "random_tick_speed default");
  check(facile::world::save::default_game_rule("advance_weather") == 1, "advance_weather default");
  check(facile::world::save::default_game_rule("tnt_explosion_drop_decay") == 0, "tnt drop decay");
  check(!facile::world::save::default_game_rule("nope"), "unknown rule");
  check(facile::world::save::is_int_game_rule("random_tick_speed"), "int rule");
  check(facile::world::save::is_int_game_rule("max_minecart_speed") == false, "not in 58");
  check(!facile::world::save::is_int_game_rule("keep_inventory"), "bool rule");
}

void test_difficulty() {
  check(facile::world::save::difficulty_name(0) == "peaceful", "peaceful");
  check(facile::world::save::difficulty_name(1) == "easy", "easy");
  check(facile::world::save::difficulty_name(2) == "normal", "normal");
  check(facile::world::save::difficulty_name(3) == "hard", "hard");
  check(facile::world::save::difficulty_from_name("hard") == 3, "hard id");
  check(facile::world::save::difficulty_from_name("???") == 2, "unknown -> normal");
  Level l;
  l.set_difficulty(3);
  check(l.difficulty == "hard" && l.difficulty_value() == 3, "set difficulty");
}

void test_level_round_trip() {
  auto dir = scratch("level");
  Level level;
  level.name = "My World";
  level.seed = 42;
  level.game_mode = 1;
  level.creative = true;
  level.previous_game_mode = 0;
  level.time = 1000;
  level.day_time = 6000;
  level.end_clock = 7000;
  level.health = 18.5f;
  level.food = 17;
  level.saturation = 3.5f;
  level.xp_level = 5;
  level.xp_progress = 0.25f;
  level.xp_total = 123;
  level.selected_slot = 3;
  level.on_ground = true;
  level.fall_flying = true;
  level.dimension = "minecraft:the_nether";
  level.difficulty = "hard";
  level.hardcore = true;
  level.difficulty_locked = true;
  level.allow_commands = true;
  level.world_spawn = std::array<std::int32_t, 3>{10, 64, -5};
  level.world_spawn_angle = {90.0f, 0.0f};
  level.weather.raining = true;
  level.weather.rain_time = 500;
  level.enabled_features = {"minecraft:vanilla", "minecraft:minecart_improvements"};
  level.data_packs = std::make_pair(std::vector<std::string>{"vanilla"}, std::vector<std::string>{});
  level.game_rules["keep_inventory"] = 1;
  level.game_rules["random_tick_speed"] = 0;
  level.position = std::array<double, 3>{1.5, 2.5, 3.5};
  level.rotation = {45.0f, -10.0f};
  level.motion = {0.1, -0.2, 0.3};

  PlayerItem stone;
  stone.slot = 0;
  stone.id = "minecraft:stone";
  stone.count = 5;
  level.inventory.push_back(stone);
  PlayerItem sword;
  sword.slot = 103;
  sword.id = "minecraft:diamond_helmet";
  sword.count = 1;
  sword.damage = 12;
  level.inventory.push_back(sword);

  SavedEffect effect;
  effect.id = "minecraft:speed";
  effect.duration = 100;
  effect.amplifier = 1;
  level.active_effects.push_back(effect);

  PlayerItem ender;
  ender.id = "minecraft:diamond";
  ender.count = 3;
  level.ender_items[5] = ender;

  level.recipe_book.recipes.insert("minecraft:crafting_table");
  level.recipe_book.open[0] = true;

  level.write(dir);

  // level.dat layout
  auto root = facile::world::save::read_dat(dir / "level.dat");
  check(root.has_value(), "level.dat readable");
  const Tag* data = root->get("Data");
  check(data != nullptr, "Data compound");
  check(is_int(data->get("DataVersion"), facile::world::save::kDataVersion), "DataVersion");
  check(is_int(data->get("version"), 19133), "version 19133");
  check(is_string(data->get("LevelName"), "My World"), "LevelName");
  check(is_int(data->get("GameType"), 1), "GameType creative wins");
  check(is_long(data->get("Time"), 1000), "Time");
  check(is_long(data->get("LastPlayed"), 0) == false, "LastPlayed set");
  check(is_int(data->get("previousPlayerGameType"), 0) == false, "no player prev here");
  {
    const Tag* spawn = data->get("spawn");
    check(spawn != nullptr, "spawn compound");
    const Tag* pos = spawn->get("pos");
    check(pos && pos->type() == facile::core::nbt::Type::IntArray, "spawn pos int array");
    auto& v = std::get<std::vector<std::int32_t>>(pos->value);
    check(v.size() == 3 && v[0] == 10 && v[1] == 64 && v[2] == -5, "spawn pos");
    check(is_string(spawn->get("dimension"), "minecraft:overworld"), "spawn dimension");
    check(spawn->get("yaw") && spawn->get("yaw")->type() == facile::core::nbt::Type::Float, "spawn yaw float");
  }
  {
    const Tag* d = data->get("difficulty_settings");
    check(d && is_string(d->get("difficulty"), "hard") && is_byte(d->get("hardcore"), 1) &&
              is_byte(d->get("locked"), 1),
          "difficulty_settings");
  }
  check(is_byte(data->get("initialized"), 1), "initialized");
  check(is_byte(data->get("allowCommands"), 1), "allowCommands");
  check(is_byte(data->get("WasModded"), 0), "WasModded default");
  check(data->get("singleplayer_uuid") != nullptr, "singleplayer_uuid");
  check(data->get("DataPacks") != nullptr, "DataPacks");
  check(data->get("enabled_features") != nullptr, "enabled_features written");
  check(data->get("version_history") != nullptr, "version_history");

  // saved data
  check(facile::world::save::read_saved_data(dir, "weather").has_value(), "weather.dat");
  check(facile::world::save::read_saved_data(dir, "world_clocks").has_value(), "world_clocks.dat");
  check(facile::world::save::read_saved_data(dir, "world_gen_settings").has_value(), "world_gen_settings.dat");
  auto rules = facile::world::save::read_saved_data(dir, "game_rules");
  check(rules.has_value(), "game_rules.dat");
  check(is_byte(rules->get("minecraft:keep_inventory"), 1), "keep_inventory byte");
  check(is_int(rules->get("minecraft:random_tick_speed"), 0), "random_tick_speed int");
  check(is_int(rules->get("minecraft:max_minecart_speed"), facile::world::save::kMaxMinecartSpeedDefault),
        "max_minecart_speed with feature");
  check(!rules->get("minecraft:nope"), "no unknown rules");

  // clocks
  auto clocks = facile::world::save::read_saved_data(dir, "world_clocks");
  check(is_long(clocks->get("minecraft:overworld")->get("total_ticks"), 6000), "overworld total_ticks");
  check(is_long(clocks->get("minecraft:the_end")->get("total_ticks"), 7000), "end total_ticks");
  // seed
  auto wgs = facile::world::save::read_saved_data(dir, "world_gen_settings");
  check(is_long(wgs->get("seed"), 42), "world gen seed");

  // player file
  check(std::filesystem::exists(dir / "players" / "data"), "players/data");
  Uuid u;
  {
    auto uuid_tag = data->get("singleplayer_uuid");
    u = *facile::world::save::uuid_from_tag(uuid_tag);
  }
  auto player_path = dir / "players" / "data" / (facile::world::save::uuid_text(u) + ".dat");
  check(std::filesystem::exists(player_path), "player file name");
  auto player = facile::world::save::read_dat(player_path);
  check(player.has_value(), "player file reads");
  check(player->get("UUID") != nullptr, "UUID");
  check(is_int(player->get("DataVersion"), facile::world::save::kDataVersion), "player DataVersion");
  check(is_byte(player->get("OnGround"), 1), "OnGround");
  check(is_byte(player->get("FallFlying"), 1), "FallFlying");
  check(is_string(player->get("Dimension"), "minecraft:the_nether"), "Dimension");
  check(is_int(player->get("SelectedItemSlot"), 3), "SelectedItemSlot");
  check(is_int(player->get("XpLevel"), 5), "XpLevel");
  check(is_int(player->get("playerGameType"), 1), "playerGameType");
  check(is_int(player->get("previousPlayerGameType"), 0), "previousPlayerGameType");
  {
    const Tag* abilities = player->get("abilities");
    check(abilities != nullptr, "abilities");
    check(is_byte(abilities->get("flying"), 0), "creative not flying writes 0");
    check(is_byte(abilities->get("mayfly"), 1), "mayfly");
    check(is_byte(abilities->get("invulnerable"), 1), "invulnerable");
    check(is_byte(abilities->get("instabuild"), 1), "instabuild");
    check(is_byte(abilities->get("mayBuild"), 1), "mayBuild");
    check(abilities->get("flySpeed") && abilities->get("walkSpeed"), "speeds defaults");
  }
  {
    const Tag* inv = player->get("Inventory");
    check(inv && inv->type() == facile::core::nbt::Type::List, "Inventory list");
    bool found_stone = false;
    for (const Tag& it : *inv->as_list())
      if (is_string(it.get("id"), "minecraft:stone") && is_int(it.get("count"), 5) &&
          is_byte(it.get("Slot"), 0))
        found_stone = true;
    check(found_stone, "stone in inventory");
    const Tag* eq = player->get("equipment");
    check(eq != nullptr && eq->get("head") != nullptr, "equipment head");
    check(is_int(eq->get("head")->get("components")->get("minecraft:damage"), 12), "helmet damage component");
    check(is_int(eq->get("head")->get("count"), 1), "helmet count");
  }
  {
    const Tag* fx = player->get("active_effects");
    check(fx && fx->type() == facile::core::nbt::Type::List && fx->as_list()->size() == 1, "active_effects");
    const Tag& e = (*fx->as_list())[0];
    check(is_string(e.get("id"), "minecraft:speed") && is_int(e.get("duration"), 100) &&
              is_byte(e.get("amplifier"), 1) && is_byte(e.get("show_icon"), 1),
          "effect fields");
  }
  {
    const Tag* ender = player->get("EnderItems");
    check(ender && ender->type() == facile::core::nbt::Type::List && ender->as_list()->size() == 1,
          "EnderItems");
    const Tag& e = (*ender->as_list())[0];
    check(is_byte(e.get("Slot"), 5) && is_string(e.get("id"), "minecraft:diamond") && is_int(e.get("count"), 3),
          "ender item slot");
  }
  {
    const Tag* rb = player->get("recipeBook");
    check(rb != nullptr && rb->get("recipes") != nullptr && rb->get("toBeDisplayed") != nullptr, "recipeBook");
    check(is_byte(rb->get("isGuiOpen"), 1), "recipe book open");
  }

  // read back
  auto read = Level::read(dir);
  check(read.has_value(), "Level::read");
  check(read->name == "My World", "name");
  check(read->seed == 42, "seed read");
  check(read->time == 1000 && read->day_time == 6000 && read->end_clock == 7000, "times read");
  check(read->difficulty == "hard" && read->hardcore && read->difficulty_locked, "difficulty read");
  check(read->allow_commands.has_value() && *read->allow_commands, "allowCommands read");
  check(read->enabled_features.size() == 2, "enabled_features read");
  check(read->game_rule("keep_inventory") == 1, "game_rule keep_inventory");
  check(read->game_rule("random_tick_speed") == 0, "game_rule random_tick_speed");
  check(read->game_rule("max_minecart_speed") == facile::world::save::kMaxMinecartSpeedDefault,
        "max_minecart_speed read");
  check(read->weather.raining && read->weather.rain_time == 500, "weather read");
  check(read->world_spawn.has_value() && (*read->world_spawn)[0] == 10, "world_spawn read");
  check(read->dimension == "minecraft:the_nether", "player dimension read");
  check(read->health == 18.5f && read->food == 17 && read->saturation == 3.5f, "health/food read");
  check(read->xp_level == 5 && read->xp_total == 123 && read->xp_progress == 0.25f, "xp read");
  check(read->inventory.size() == 2, "inventory size read");
  check(read->inventory[0].id == "minecraft:stone" && read->inventory[0].count == 5, "stone read");
  check(read->inventory[1].damage == 12, "damage read");
  check(read->active_effects.size() == 1 && read->active_effects[0].id == "minecraft:speed", "effect read");
  check(read->ender_items[5].has_value() && read->ender_items[5]->id == "minecraft:diamond", "ender read");
  check(read->recipe_book.recipes.count("minecraft:crafting_table") == 1, "recipe read");
  check(read->singleplayer_file, "singleplayer_file");
  check(read->player_extra.has_value(), "player_extra");
}

void test_legacy_migration() {
  auto dir = scratch("legacy");
  // A pre-26.3 level.dat with legacy keys, inline Player, SpawnX, GameRules.
  Compound player;
  player["Health"] = Tag::float_(15.0f);
  player["Dimension"] = Tag::string("minecraft:overworld");
  Compound data;
  data["LevelName"] = Tag::string("Old");
  data["GameType"] = Tag::int_(0);
  data["SpawnX"] = Tag::int_(1);
  data["SpawnY"] = Tag::int_(2);
  data["SpawnZ"] = Tag::int_(3);
  data["DayTime"] = Tag::long_(999);
  data["Time"] = Tag::long_(100);
  data["raining"] = Tag::byte(1);
  data["Difficulty"] = Tag::byte(3);
  data["hardcore"] = Tag::byte(1);
  data["WorldGenSettings"] = Tag::compound(Compound{{"seed", Tag::long_(555)}});
  data["Player"] = Tag::compound(player);
  Compound gamerules;
  gamerules["keepInventory"] = Tag::byte(1);
  data["GameRules"] = Tag::compound(gamerules);
  Compound root;
  root["Data"] = Tag::compound(data);
  facile::world::save::write_dat(dir / "level.dat", Tag::compound(root));

  auto read = Level::read(dir);
  check(read.has_value(), "legacy read");
  check(read->name == "Old", "legacy name");
  check(read->world_spawn.has_value() && (*read->world_spawn)[0] == 1 && (*read->world_spawn)[1] == 2 &&
            (*read->world_spawn)[2] == 3,
        "legacy SpawnX/Y/Z");
  check(read->day_time == 999, "legacy DayTime");
  check(read->weather.raining, "legacy raining key");
  check(read->seed == 555, "legacy WorldGenSettings seed");
  check(read->health == 15.0f, "legacy inline Player");
  check(!read->singleplayer_file, "no player file");
  // hard difficulty comes only from difficulty_settings in 26.3; legacy keys are not read.
  check(read->difficulty == "normal", "legacy Difficulty not read");

  read->write(dir);
  auto root2 = facile::world::save::read_dat(dir / "level.dat");
  const Tag* data2 = root2->get("Data");
  for (const char* key : {"Player", "WorldGenSettings", "DayTime", "SpawnX", "SpawnY", "SpawnZ", "raining",
                          "Difficulty", "hardcore", "GameRules"})
    check(data2->get(key) == nullptr, std::string("legacy key removed: ") + key);
  check(data2->get("spawn") != nullptr, "new spawn");
  check(std::filesystem::exists(dir / "data" / "minecraft" / "world_gen_settings.dat"),
        "world_gen_settings moved out");
  check(std::filesystem::exists(dir / "players" / "data"), "player file written");
}

void test_dat_old_fallback() {
  auto dir = scratch("old");
  Compound data;
  data["LevelName"] = Tag::string("Backup");
  Compound root;
  root["Data"] = Tag::compound(data);
  Tag root_tag = Tag::compound(root);
  facile::world::save::write_dat(dir / "level.dat", root_tag);
  facile::world::save::write_dat(dir / "level.dat", root_tag); // second write makes level.dat_old
  // corrupt current and rely on .dat_old.
  {
    std::ofstream out(dir / "level.dat", std::ios::binary | std::ios::trunc);
    out << "not a gzip nbt";
  }
  auto read = Level::read(dir);
  check(read.has_value() && read->name == "Backup", "level.dat_old fallback");
  auto summary = Level::read_summary(dir);
  check(!summary.has_value() || summary->name != "Backup", "read_summary no old fallback");
}

void test_player_unknown_fields_preserved() {
  auto dir = scratch("unknown");
  Level level;
  Compound extra;
  extra["mystery_key"] = Tag::string("keep");
  extra["CustomName"] = Tag::string("Bob");
  level.player_extra = Tag::compound(extra);
  level.player_uuid = Uuid{{1, 2, 3, 4}};

  PlayerItem item;
  item.slot = 0;
  item.id = "minecraft:stone";
  item.count = 2;
  Compound components;
  components["minecraft:custom_name"] = Tag::string("Shiny");
  components["minecraft:lore"] = Tag::list(List{});
  Compound raw;
  raw["id"] = Tag::string("minecraft:stone");
  raw["count"] = Tag::int_(2);
  raw["components"] = Tag::compound(components);
  item.raw = Tag::compound(raw);
  level.inventory.push_back(item);

  level.write_player(dir);
  auto path = dir / "players" / "data" / (facile::world::save::uuid_text(level.player_uuid.value()) + ".dat");
  auto player = facile::world::save::read_dat(path);
  check(player.has_value(), "player written");
  check(is_string(player->get("mystery_key"), "keep"), "unknown top-level preserved");
  check(is_string(player->get("CustomName"), "Bob"), "unknown CustomName preserved");
  const Tag* inv = player->get("Inventory");
  check(inv && !inv->as_list()->empty(), "inventory present");
  const Tag& it0 = inv->as_list()->front();
  check(is_string(it0.get("components")->get("minecraft:custom_name"), "Shiny"), "custom_name component kept");
  check(it0.get("components")->get("minecraft:lore") != nullptr, "lore component kept");
  check(is_int(it0.get("count"), 2), "count from typed field");
}

void test_item_counts() {
  // count falls back to one outside 1..=99; Count legacy key; air rejected; identifier rules.
  auto make = [](const std::string& id, std::optional<Tag> count, std::optional<Tag> legacy) {
    Compound c;
    c["id"] = Tag::string(id);
    if (count) c["count"] = *count;
    if (legacy) c["Count"] = *legacy;
    return Tag::compound(c);
  };
  Level level;
  Compound p;
  List inv;
  inv.push_back(make("minecraft:stone", Tag::int_(-1), std::nullopt)); // -> 1
  inv.push_back(make("minecraft:stone", Tag::int_(100), std::nullopt)); // -> 1
  inv.push_back(make("stone", Tag::int_(64), std::nullopt)); // namespace defaulted
  inv.push_back(make("minecraft:air", Tag::int_(1), std::nullopt)); // dropped
  inv.push_back(make("Minecraft:Stone", Tag::int_(1), std::nullopt)); // invalid (uppercase) dropped
  inv.push_back(make("minecraft:stone", std::nullopt, Tag::int_(7))); // legacy Count
  p["Inventory"] = Tag::list(inv);
  level.read_player(Tag::compound(p));
  int stones = 0;
  std::uint32_t last_count = 0;
  for (const auto& i : level.inventory)
    if (i.id == "minecraft:stone") {
      ++stones;
      last_count = i.count;
    }
  check(stones == 4, "four stones after filtering, got " + std::to_string(stones));
  check(last_count == 7, "legacy Count read");
}

void test_recipe_book() {
  // both lists required; bare ids qualified; flags read; write omits defaults.
  Compound c;
  c["recipes"] = Tag::list(List{Tag::string("crafting_table"), Tag::string("minecraft:stick")});
  c["toBeDisplayed"] = Tag::list(List{Tag::string("minecraft:stick")});
  c["isGuiOpen"] = Tag::byte(1);
  c["isFurnaceFilteringCraftable"] = Tag::byte(1);
  Tag book_tag = Tag::compound(c); auto book = RecipeBook::read(&book_tag);
  check(book.recipes.count("minecraft:crafting_table") == 1, "bare id qualified");
  check(book.recipes.count("minecraft:stick") == 1, "qualified id kept");
  check(book.to_be_displayed.count("minecraft:stick") == 1, "to be displayed");
  check(book.open[0], "isGuiOpen");
  check(book.filtering[1], "isFurnaceFilteringCraftable");

  // missing toBeDisplayed -> defaults
  Compound only_recipes;
  only_recipes["recipes"] = Tag::list(List{Tag::string("x")});
  Tag only_tag = Tag::compound(only_recipes); check(RecipeBook::read(&only_tag).recipes.empty(), "needs both lists");
  check(RecipeBook::read(nullptr).recipes.empty(), "null recipe book");

  auto out = book.write();
  check(out.get("recipes") != nullptr && out.get("toBeDisplayed") != nullptr, "write lists");
  check(is_byte(out.get("isGuiOpen"), 1), "write open");
  check(out.get("isSmokerGuiOpen") == nullptr, "omit default false");
  auto round = RecipeBook::read(&out);
  check(round == book, "recipe book round trip");
}

void test_effects() {
  // defaults; unsigned byte amplifier; hidden chain; write shape.
  Compound c;
  c["id"] = Tag::string("minecraft:regeneration");
  c["duration"] = Tag::int_(50);
  Level level;
  Compound p;
  p["active_effects"] = Tag::list(List{Tag::compound(c)});
  level.read_player(Tag::compound(p));
  check(level.active_effects.size() == 1, "one effect");
  check(level.active_effects[0].particles && level.active_effects[0].icon, "particles/icon defaults");
  check(!level.active_effects[0].ambient, "ambient default");

  // unsigned byte amplifier 255 (stored as byte -1)
  Compound amp;
  amp["id"] = Tag::string("minecraft:strength");
  amp["amplifier"] = Tag::byte(-1);
  Level l2;
  Compound p2;
  p2["active_effects"] = Tag::list(List{Tag::compound(amp)});
  l2.read_player(Tag::compound(p2));
  check(l2.active_effects[0].amplifier == 255, "unsigned byte amplifier 255");

  // hidden effect
  Compound hidden;
  hidden["duration"] = Tag::int_(10);
  Compound outer;
  outer["id"] = Tag::string("minecraft:poison");
  outer["duration"] = Tag::int_(5);
  outer["hidden_effect"] = Tag::compound(hidden);
  Level l3;
  Compound p3;
  p3["active_effects"] = Tag::list(List{Tag::compound(outer)});
  l3.read_player(Tag::compound(p3));
  check(l3.active_effects[0].hidden && l3.active_effects[0].hidden->duration == 10, "hidden effect");

  // write shape: no active_effects when empty; amplifier clamped; hidden written
  Level l4;
  l4.active_effects.push_back(l3.active_effects[0]);
  auto tag = l4.player_tag();
  const Tag* fx = tag.get("active_effects");
  check(fx && fx->as_list()->size() == 1, "effects written");
  check((*fx->as_list())[0].get("hidden_effect") != nullptr, "hidden written");
}

void test_write_modes() {
  auto dir = scratch("modes");
  Level level;
  level.name = "M";
  level.write_without_player(dir);
  check(std::filesystem::exists(dir / "level.dat"), "level.dat");
  check(!std::filesystem::exists(dir / "players"), "no player dir for write_without_player");

  auto upload = scratch("upload");
  level.write_upload(upload);
  auto root = facile::world::save::read_dat(upload / "level.dat");
  check(root->get("Data")->get("singleplayer_uuid") == nullptr, "upload has no singleplayer_uuid");
  check(!std::filesystem::exists(upload / "players"), "upload has no player file");
  check(!std::filesystem::exists(upload / "data" / "minecraft" / "weather.dat"), "upload no weather");
  check(std::filesystem::exists(upload / "data" / "minecraft" / "world_gen_settings.dat"),
        "upload has worldgen");
  check(std::filesystem::exists(upload / "data" / "minecraft" / "game_rules.dat"), "upload has rules");

  // explicit player file
  auto pdir = scratch("writeplayer");
  Level lp;
  lp.player_uuid = Uuid{{9, 0, 0, 0}};
  lp.write_player(pdir);
  check(std::filesystem::exists(pdir / "players" / "data" / "00000009-0000-0000-0000-000000000000.dat"),
        "write_player file");
}

void test_recovery() {
  auto dir = scratch("recover");
  Compound data;
  data["LevelName"] = Tag::string("Rec");
  Compound root;
  root["Data"] = Tag::compound(data);
  facile::world::save::write_dat(dir / "level.dat", Tag::compound(root));
  facile::world::save::write_dat(dir / "level.dat", Tag::compound(root)); // makes level.dat_old
  // break current
  { std::ofstream out(dir / "level.dat", std::ios::binary | std::ios::trunc); out << "junk"; }

  check(facile::world::save::level_dat_issue(dir, false).has_value(), "issue on broken level.dat");
  check(!facile::world::save::level_dat_issue(dir, true).has_value(), "old fine");
  check(facile::world::save::level_data_needs_recovery(dir).has_value(), "needs recovery");
  check(facile::world::save::fall_back_to_level_dat_old(dir), "fall back to old");
  check(!facile::world::save::level_dat_issue(dir, false).has_value(), "recovered");

  // empty folder is not a broken world
  auto empty = scratch("empty");
  check(!facile::world::save::level_data_needs_recovery(empty).has_value(), "empty world not broken");
  auto missing = empty / "nope";
  check(!facile::world::save::level_data_needs_recovery(missing).has_value(), "missing world not broken");
}

void test_dimension_dir() {
  check(facile::world::save::dimension_dir("/w", "minecraft:overworld") ==
            std::filesystem::path("/w/dimensions/minecraft/overworld"),
        "overworld dim");
  check(facile::world::save::dimension_dir("/w", "minecraft:the_nether") ==
            std::filesystem::path("/w/dimensions/minecraft/the_nether"),
        "nether dim");
  check(facile::world::save::dimension_dir("/w", "custom:x") ==
            std::filesystem::path("/w/dimensions/custom/x"),
        "custom dim");
  check(facile::world::save::dimension_dir("/w", "overworld") ==
            std::filesystem::path("/w/dimensions/minecraft/overworld"),
        "no namespace defaults minecraft");
}

} // namespace

int main() {
  test_uuid();
  test_dat_io();
  test_saved_data();
  test_session_lock();
  test_world_presets();
  test_game_rules();
  test_difficulty();
  test_level_round_trip();
  test_legacy_migration();
  test_dat_old_fallback();
  test_player_unknown_fields_preserved();
  test_item_counts();
  test_recipe_book();
  test_effects();
  test_write_modes();
  test_recovery();
  test_dimension_dir();

  if (failures == 0) {
    std::cout << "world_save tests passed\n";
    return 0;
  }
  std::cerr << failures << " failure(s)\n";
  return 1;
}
