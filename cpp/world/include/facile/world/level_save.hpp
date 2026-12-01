#pragma once

#include "facile/core/nbt.hpp"
#include "facile/core/random.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace facile::world::save {

// World persistence in the vanilla 26.3 layout, ported from
// horizon-client/src/save.rs. It owns the files around the chunk regions:
// `level.dat`, `data/minecraft/*.dat`, `players/data/<uuid>.dat` and
// `session.lock`. Chunk records themselves stay in region.rs.
//
// The player compound is modelled field by field like the Rust `Level`, but
// item stacks keep their original compound in `PlayerItem::raw`: components
// this port does not model (enchantments, containers, written books) survive a
// load/save cycle unchanged, and only id, count and the `minecraft:damage`
// component are rewritten from the typed fields.

inline constexpr std::int32_t kDataVersion = 5023; // 26.3's WorldVersion.dataVersion()
inline constexpr std::string_view kVersionName = "26.3";

using facile::core::nbt::Tag;

// ---- UUIDs (vanilla's four-int form) ---------------------------------------

struct Uuid {
  std::array<std::int32_t, 4> words{};

  friend bool operator==(const Uuid&, const Uuid&) = default;
};

[[nodiscard]] std::string uuid_text(const Uuid& uuid);
[[nodiscard]] std::optional<Uuid> uuid_from_text(std::string_view text);
// Version 4, from a process-wide SplitMix64 counter.
[[nodiscard]] Uuid random_uuid();
// `Mth.createInsecureUUID`: the random's first two longs.
[[nodiscard]] Uuid insecure_uuid(facile::core::LegacyRandom& random);
[[nodiscard]] Tag uuid_tag(const Uuid& uuid);
[[nodiscard]] std::optional<Uuid> uuid_from_tag(const Tag* tag);

// ---- .dat files ------------------------------------------------------------

// `LevelStorageSource.collectIssues`: why a level.dat cannot be read.
enum class DatIssueKind { Missing, Unreadable };

struct DatIssue {
  DatIssueKind kind = DatIssueKind::Missing;
  std::string message;

  friend bool operator==(const DatIssue&, const DatIssue&) = default;
};

// Gzip NBT, or plain NBT when the gzip envelope is absent.
[[nodiscard]] std::optional<Tag> read_dat(const std::filesystem::path& path);
[[nodiscard]] std::optional<Tag> read_level_dat(const std::filesystem::path& dir);
[[nodiscard]] std::optional<DatIssue> level_dat_issue(const std::filesystem::path& dir,
                                                      bool old);
[[nodiscard]] std::optional<DatIssue> level_data_needs_recovery(
    const std::filesystem::path& world);
[[nodiscard]] bool restore_level_data_from_old(const std::filesystem::path& dir);
[[nodiscard]] bool fall_back_to_level_dat_old(const std::filesystem::path& world);

// Vanilla's `<name>_new` + `<name>.dat_old` replacement. Throws
// std::runtime_error when a file cannot be written or renamed.
void write_dat(const std::filesystem::path& path, Tag tag);
void write_dat_durable(const std::filesystem::path& path, Tag tag);
void write_durable(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);

// `SavedDataStorage`: `<world>/data/minecraft/<name>.dat`, whose root has the
// payload under `data` and the current `DataVersion`.
[[nodiscard]] std::filesystem::path saved_data_path(const std::filesystem::path& world,
                                                    std::string_view name);
[[nodiscard]] std::optional<Tag> read_saved_data(const std::filesystem::path& world,
                                                 std::string_view name);
void write_saved_data(const std::filesystem::path& world, std::string_view name, Tag data);

// `dimensions/<namespace>/<path>`.
[[nodiscard]] std::filesystem::path dimension_dir(const std::filesystem::path& world,
                                                  std::string_view dimension);

// ---- session.lock ----------------------------------------------------------

// `DirectoryLock`: an exclusive OS lock on `session.lock` whose body is the
// UTF-16BE snowman, so two instances cannot open the same world.
class SessionLock {
 public:
  // On failure returns nullopt and, when `error` is given, why.
  [[nodiscard]] static std::optional<SessionLock> acquire(
      const std::filesystem::path& world, std::string* error = nullptr);
  // `DirectoryLock.isLocked`: another copy holds the lock. A missing file is
  // not locked; an unreadable one is.
  [[nodiscard]] static bool is_locked(const std::filesystem::path& world);

  SessionLock(SessionLock&& other) noexcept;
  SessionLock& operator=(SessionLock&& other) noexcept;
  SessionLock(const SessionLock&) = delete;
  SessionLock& operator=(const SessionLock&) = delete;
  ~SessionLock();

 private:
  explicit SessionLock(std::intptr_t handle) : handle_(handle) {}

  std::intptr_t handle_ = -1;
};

// ---- game rules ------------------------------------------------------------

struct GameRule {
  std::string_view name;
  std::int32_t default_value;
};

// Default rules of a new 26.3 world, in registration order.
inline constexpr std::array<GameRule, 58> kGameRules = {{
    {"spawn_wandering_traders", 1},
    {"block_drops", 1},
    {"reduced_debug_info", 0},
    {"show_death_messages", 1},
    {"spawner_blocks_work", 1},
    {"spawn_monsters", 1},
    {"tnt_explodes", 1},
    {"player_movement_check", 1},
    {"immediate_respawn", 0},
    {"block_explosion_drop_decay", 1},
    {"spread_vines", 1},
    {"max_entity_cramming", 24},
    {"forgive_dead_players", 1},
    {"fall_damage", 1},
    {"send_command_feedback", 1},
    {"global_sound_events", 1},
    {"elytra_movement_check", 1},
    {"fire_spread_radius_around_player", 128},
    {"freeze_damage", 1},
    {"mob_explosion_drop_decay", 1},
    {"natural_health_regeneration", 1},
    {"players_nether_portal_default_delay", 80},
    {"mob_drops", 1},
    {"log_admin_commands", 1},
    {"mob_griefing", 1},
    {"spawn_mobs", 1},
    {"pvp", 1},
    {"spectators_generate_chunks", 1},
    {"max_command_sequence_length", 65536},
    {"players_nether_portal_creative_delay", 0},
    {"players_sleeping_percentage", 100},
    {"advance_weather", 1},
    {"max_block_modifications", 32768},
    {"max_command_forks", 65536},
    {"drowning_damage", 1},
    {"command_block_output", 1},
    {"locator_bar", 1},
    {"show_advancement_messages", 1},
    {"respawn_radius", 10},
    {"raids", 1},
    {"spawn_phantoms", 1},
    {"max_snow_accumulation_height", 1},
    {"limited_crafting", 0},
    {"allow_entering_nether_using_portals", 1},
    {"lava_source_conversion", 0},
    {"tnt_explosion_drop_decay", 0},
    {"universal_anger", 0},
    {"keep_inventory", 0},
    {"spawn_patrols", 1},
    {"random_tick_speed", 3},
    {"fire_damage", 1},
    {"entity_drops", 1},
    {"advance_time", 1},
    {"command_blocks_work", 1},
    {"spawn_wardens", 1},
    {"water_source_conversion", 1},
    {"projectiles_can_break_blocks", 1},
    {"ender_pearls_vanish_on_death", 1},
}};

// Integer-valued rules; the others are booleans stored as bytes.
inline constexpr std::array<std::string_view, 11> kIntGameRules = {
    "max_snow_accumulation_height", "random_tick_speed",
    "max_entity_cramming",          "fire_spread_radius_around_player",
    "players_nether_portal_default_delay",
    "max_command_sequence_length",  "players_nether_portal_creative_delay",
    "players_sleeping_percentage",  "max_block_modifications",
    "max_command_forks",            "respawn_radius",
};

// `max_minecart_speed`, available with the minecart_improvements feature.
inline constexpr std::string_view kMaxMinecartSpeedRule = "max_minecart_speed";
inline constexpr std::int32_t kMaxMinecartSpeedDefault = 8;
inline constexpr std::int32_t kMaxMinecartSpeedMin = 1;
inline constexpr std::int32_t kMaxMinecartSpeedMax = 1000;
inline constexpr std::string_view kMinecartImprovements = "minecraft:minecart_improvements";

[[nodiscard]] std::optional<std::int32_t> default_game_rule(std::string_view name);
[[nodiscard]] bool is_int_game_rule(std::string_view name);

// ---- world presets ---------------------------------------------------------

enum class WorldPreset { Normal, Flat, LargeBiomes, Amplified, SingleBiomeSurface, Debug };

inline constexpr std::array<WorldPreset, 5> kWorldPresets = {
    WorldPreset::Normal, WorldPreset::Flat, WorldPreset::LargeBiomes,
    WorldPreset::Amplified, WorldPreset::SingleBiomeSurface};

[[nodiscard]] std::string_view world_preset_id(WorldPreset preset);
[[nodiscard]] std::optional<WorldPreset> world_preset_from_id(std::string_view id);
[[nodiscard]] std::string_view world_preset_label(WorldPreset preset);
[[nodiscard]] WorldPreset world_preset_next(WorldPreset preset);
[[nodiscard]] WorldPreset world_preset_prev(WorldPreset preset);
// The preset a saved overworld generator was made with.
[[nodiscard]] WorldPreset world_preset_of_generator(const Tag& generator);

struct WorldGen {
  WorldPreset preset = WorldPreset::Normal;
  bool structures = true;
  bool bonus_chest = false;

  friend bool operator==(const WorldGen&, const WorldGen&) = default;
};

// `world_gen_settings.dat` (26.3) or `level.dat`'s `Data.WorldGenSettings`.
[[nodiscard]] std::optional<Tag> world_gen_settings(const std::filesystem::path& world);
[[nodiscard]] std::optional<WorldGen> read_world_gen(const std::filesystem::path& world);
[[nodiscard]] std::string_view saved_world_preset(const std::filesystem::path& world);

void write_world_gen_settings(const std::filesystem::path& dir, std::int64_t seed,
                              WorldGen options = {});
void write_world_gen_settings_with(const std::filesystem::path& dir, std::int64_t seed,
                                   WorldGen options, std::optional<Tag> flat_settings,
                                   std::string_view single_biome = "minecraft:plains");

// ---- player data -----------------------------------------------------------

struct Weather {
  std::int32_t clear_time = 0;
  std::int32_t rain_time = 0;
  std::int32_t thunder_time = 0;
  bool raining = false;
  bool thundering = false;

  friend bool operator==(const Weather&, const Weather&) = default;
};

struct RespawnPoint {
  std::string dimension = "minecraft:overworld";
  std::array<std::int32_t, 3> pos{};
  float yaw = 0;
  float pitch = 0;
  bool forced = false;

  friend bool operator==(const RespawnPoint&, const RespawnPoint&) = default;
};

struct LastDeath {
  std::string dimension;
  std::array<std::int32_t, 3> pos{};

  friend bool operator==(const LastDeath&, const LastDeath&) = default;
};

struct SavedEffect {
  std::string id;
  std::int32_t duration = 0;
  std::int32_t amplifier = 0;
  bool ambient = false;
  bool particles = true;
  bool icon = true;
  std::shared_ptr<SavedEffect> hidden;

  friend bool operator==(const SavedEffect& a, const SavedEffect& b) {
    return a.id == b.id && a.duration == b.duration && a.amplifier == b.amplifier &&
           a.ambient == b.ambient && a.particles == b.particles && a.icon == b.icon &&
           (a.hidden ? (b.hidden && *a.hidden == *b.hidden) : !b.hidden);
  }
};

struct PlayerItem {
  std::uint8_t slot = 0;
  std::string id;
  std::uint32_t count = 1;
  std::uint32_t damage = 0;
  // The item compound as loaded. Kept so components this port does not model
  // survive; id/count/damage are written from the typed fields.
  Tag raw;

  friend bool operator==(const PlayerItem&, const PlayerItem&) = default;
};

// `ServerRecipeBook`/`RecipeBookSettings`: the four books' GUI/filter flags
// and the known recipes.
struct RecipeBook {
  std::array<bool, 4> open{};
  std::array<bool, 4> filtering{};
  std::set<std::string> recipes;
  std::set<std::string> to_be_displayed;

  [[nodiscard]] static RecipeBook read(const Tag* tag);
  [[nodiscard]] Tag write() const;

  friend bool operator==(const RecipeBook&, const RecipeBook&) = default;
};

// The world and player state in level.dat, the saved-data files and the
// player file, mirroring horizon-client's `save::Level`.
struct Level {
  // World
  std::string name = "World";
  std::int64_t seed = 0;
  bool creative = false;
  std::int32_t game_mode = 0;
  std::optional<std::int32_t> previous_game_mode;
  std::int64_t time = 0;
  std::int64_t day_time = 0;
  std::optional<std::int64_t> end_clock;
  // The world spawn or a legacy bare Overworld spawn column.
  std::optional<std::array<double, 3>> spawn;
  // A respawn point resolved through its block (bed, anchor, forced point).
  std::optional<RespawnPoint> respawn_elsewhere;

  // Player
  std::optional<std::array<double, 3>> position;
  std::array<float, 2> rotation{0, 0};
  float health = 20;
  float absorption = 0;
  std::int32_t food = 20;
  float saturation = 5;
  // (slot, item): 0..35 inventory, 100..103 armor (feet..head), 150 offhand.
  std::vector<PlayerItem> inventory;
  std::int32_t xp_seed = 0;
  bool seen_credits = false;
  std::vector<std::string> post_effects;
  std::optional<LastDeath> last_death;
  std::vector<SavedEffect> active_effects;
  std::array<std::optional<PlayerItem>, 27> ender_items{};
  RecipeBook recipe_book;
  std::int32_t xp_level = 0;
  float xp_progress = 0;
  std::int32_t xp_total = 0;
  Weather weather;
  std::string dimension = "minecraft:overworld";
  std::optional<std::array<std::int32_t, 3>> world_spawn;
  std::array<float, 2> world_spawn_angle{0, 0};
  std::string difficulty = "normal";
  bool hardcore = false;
  bool difficulty_locked = false;
  std::optional<bool> allow_commands;
  std::optional<std::pair<std::vector<std::string>, std::vector<std::string>>> data_packs;
  std::vector<std::string> enabled_features;
  std::map<std::string, std::int32_t> game_rules;
  std::optional<Uuid> player_uuid;
  std::int32_t selected_slot = 0;
  std::array<double, 3> motion{0, 0, 0};
  double fall_distance = 0;
  bool on_ground = false;
  bool fall_flying = false;
  std::optional<std::int32_t> player_impulse_grace;
  std::optional<bool> player_fall_particles;
  float food_exhaustion = 0;
  std::int32_t food_tick_timer = 0;
  bool flying = false;
  std::optional<float> fly_speed;
  std::optional<Uuid> root_vehicle;
  // The player compound as loaded, for fields this port does not model.
  std::optional<Tag> player_extra;
  // The player was read from the file level.dat names.
  bool singleplayer_file = false;

  [[nodiscard]] static std::optional<Level> read(const std::filesystem::path& dir);
  // level.dat alone, without the level.dat_old fallback.
  [[nodiscard]] static std::optional<Level> read_summary(const std::filesystem::path& dir);

  void read_player(const Tag& player);
  [[nodiscard]] Tag player_tag() const;

  // A world without a player UUID gets one (level.dat is written with it).
  [[nodiscard]] Uuid ensure_player_uuid();

  void write(const std::filesystem::path& dir);
  void write_without_player(const std::filesystem::path& dir);
  void write_upload(const std::filesystem::path& dir);
  void write_player(const std::filesystem::path& dir);

  [[nodiscard]] std::int32_t game_rule(std::string_view name) const;
  [[nodiscard]] std::int32_t mode() const;
  void set_difficulty(int id);
  [[nodiscard]] int difficulty_value() const;
};

// The 0..3 difficulty id of a difficulty name, normal (2) for unknown names.
[[nodiscard]] int difficulty_from_name(std::string_view name);
[[nodiscard]] std::string_view difficulty_name(int id);

} // namespace facile::world::save
