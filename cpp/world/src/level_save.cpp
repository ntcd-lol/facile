#include "facile/world/level_save.hpp"

#include "facile/core/md5.hpp"
#include "facile/world/compression.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace facile::world::save {

using facile::core::nbt::Compound;
using facile::core::nbt::Limits;
using facile::core::nbt::List;
using facile::core::nbt::NamedTag;
using facile::core::nbt::Type;

namespace {

// ---- NBT reading helpers (horizon-client-core nbt_value) -------------------

std::int64_t saturating_i64(double v) {
  if (std::isnan(v)) return 0;
  if (v >= 9223372036854775808.0) return std::numeric_limits<std::int64_t>::max();
  if (v <= -9223372036854775808.0) return std::numeric_limits<std::int64_t>::min();
  return static_cast<std::int64_t>(v);
}

std::optional<std::int64_t> number(const Tag* tag) {
  if (!tag) return std::nullopt;
  switch (tag->type()) {
    case Type::Byte: return static_cast<std::int64_t>(std::get<std::int8_t>(tag->value));
    case Type::Short: return static_cast<std::int64_t>(std::get<std::int16_t>(tag->value));
    case Type::Int: return static_cast<std::int64_t>(std::get<std::int32_t>(tag->value));
    case Type::Long: return std::get<std::int64_t>(tag->value);
    case Type::Float: return saturating_i64(static_cast<double>(std::get<float>(tag->value)));
    case Type::Double: return saturating_i64(std::get<double>(tag->value));
    default: return std::nullopt;
  }
}

std::optional<double> float_value(const Tag* tag) {
  if (!tag) return std::nullopt;
  if (tag->type() == Type::Float) return static_cast<double>(std::get<float>(tag->value));
  if (tag->type() == Type::Double) return std::get<double>(tag->value);
  if (auto n = number(tag)) return static_cast<double>(*n);
  return std::nullopt;
}

std::optional<std::string> text(const Tag* tag) {
  if (!tag || tag->type() != Type::String) return std::nullopt;
  return std::get<std::string>(tag->value);
}

bool number_bool(const Tag* tag, bool fallback = false) {
  auto n = number(tag);
  return n ? (*n != 0) : fallback;
}

Tag string_tag(std::string v) { return Tag::string(std::move(v)); }

Tag byte_tag(bool v) { return Tag::byte(v ? 1 : 0); }

void put(Tag& compound, std::string key, Tag value) {
  if (auto* c = compound.as_compound()) (*c)[std::move(key)] = std::move(value);
}

void erase(Tag& compound, std::string_view key) {
  if (auto* c = compound.as_compound()) c->erase(std::string(key));
}

Tag compound_or_empty(std::optional<Tag> tag) {
  if (tag && tag->as_compound()) return *tag;
  return Tag::compound();
}

template <std::size_t N>
std::optional<std::array<double, N>> read_doubles(const Tag* tag) {
  const auto* list = tag ? tag->as_list() : nullptr;
  if (!list || list->size() != N) return std::nullopt;
  std::array<double, N> out{};
  for (std::size_t i = 0; i < N; ++i) {
    auto v = float_value(&(*list)[i]);
    if (!v) return std::nullopt;
    out[i] = *v;
  }
  return out;
}

Tag doubles_tag(std::span<const double> values) {
  List list;
  list.reserve(values.size());
  for (double v : values) list.push_back(Tag::double_(v == 0.0 ? 0.0 : v));
  return Tag::list(std::move(list));
}

Tag floats_tag(std::span<const float> values) {
  List list;
  list.reserve(values.size());
  for (float v : values) list.push_back(Tag::float_(v == 0.0f ? 0.0f : v));
  return Tag::list(std::move(list));
}

Tag strings_tag(const std::vector<std::string>& values) {
  List list;
  list.reserve(values.size());
  for (const auto& s : values) list.push_back(string_tag(s));
  return Tag::list(std::move(list));
}

std::vector<std::string> read_strings(const Tag* tag) {
  std::vector<std::string> out;
  const auto* list = tag ? tag->as_list() : nullptr;
  if (!list) return out;
  for (const Tag& t : *list)
    if (auto s = text(&t)) out.push_back(*s);
  return out;
}

// horizon-world::datafix::identifier
bool valid_namespace(std::string_view ns) {
  return std::all_of(ns.begin(), ns.end(), [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
  });
}
bool valid_path(std::string_view p) {
  return std::all_of(p.begin(), p.end(), [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' ||
           c == '/';
  });
}

std::optional<std::string> parse_identifier(std::string_view id) {
  std::string_view ns = "minecraft", path = id;
  if (auto colon = id.find(':'); colon != std::string_view::npos) {
    ns = id.substr(0, colon);
    if (ns.empty()) ns = "minecraft";
    path = id.substr(colon + 1);
  }
  if (!valid_namespace(ns) || !valid_path(path)) return std::nullopt;
  return std::string(ns) + ":" + std::string(path);
}

// ---- file helpers ----------------------------------------------------------

std::vector<std::uint8_t> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<std::uint8_t> bytes;
  if (!file) return bytes;
  bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  return bytes;
}

bool file_exists(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::exists(path, ec);
}

bool rename_file(const std::filesystem::path& from, const std::filesystem::path& to,
                 std::string* error = nullptr) {
  std::error_code ec;
  std::filesystem::rename(from, to, ec);
  if (ec) {
    if (error) *error = ec.message();
    return false;
  }
  return true;
}

std::string backup_stamp() {
  std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char buf[32];
  if (std::strftime(buf, sizeof(buf), "%Y-%m-%d_%H-%M-%S", &local) == 0) return "0";
  return buf;
}

bool write_synced(const std::filesystem::path& path, std::span<const std::uint8_t> bytes,
                  std::string* error = nullptr) {
#ifdef _WIN32
  HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    if (error) *error = "CreateFile failed: " + std::to_string(GetLastError());
    return false;
  }
  const char* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  bool ok = true;
  while (remaining > 0) {
    DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(remaining, 1u << 30));
    DWORD written = 0;
    if (!WriteFile(handle, data, chunk, &written, nullptr) || written == 0) {
      if (error) *error = "WriteFile failed: " + std::to_string(GetLastError());
      ok = false;
      break;
    }
    data += written;
    remaining -= written;
  }
  if (ok && !FlushFileBuffers(handle)) {
    if (error) *error = "FlushFileBuffers failed: " + std::to_string(GetLastError());
    ok = false;
  }
  CloseHandle(handle);
  return ok;
#else
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0) {
    if (error) *error = std::strerror(errno);
    return false;
  }
  const char* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  bool ok = true;
  while (remaining > 0) {
    ssize_t written = ::write(fd, data, remaining);
    if (written <= 0) {
      if (error) *error = std::strerror(errno);
      ok = false;
      break;
    }
    data += written;
    remaining -= static_cast<std::size_t>(written);
  }
  if (ok && ::fsync(fd) != 0) {
    if (error) *error = std::strerror(errno);
    ok = false;
  }
  ::close(fd);
  return ok;
#endif
}

void sync_folder(const std::filesystem::path& path) {
#ifndef _WIN32
  // Windows has no folder handle to sync; NTFS is journaled.
  std::error_code ec;
  std::filesystem::path dir = path.parent_path();
  if (dir.empty()) return;
  int fd = ::open(dir.c_str(), O_RDONLY);
  if (fd >= 0) {
    ::fsync(fd);
    ::close(fd);
  }
#else
  (void)path;
#endif
}

void create_parent(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::path parent = path.parent_path();
  if (!parent.empty()) std::filesystem::create_directories(parent, ec);
}

void write_dat_as(const std::filesystem::path& path, Tag tag, bool durable) {
  create_parent(path);
  auto serialized = facile::core::nbt::write_named(NamedTag{"", std::move(tag)}, Limits::saved());
  if (!serialized) throw std::runtime_error("failed to serialize NBT for " + path.string());
  std::vector<std::uint8_t> compressed =
      compression_encode(Compression::Gzip, *serialized);

  const std::string file_name = path.filename().string();
  const std::filesystem::path temporary =
      path.parent_path() / (file_name + "_new");

  std::string error;
  bool wrote;
  if (durable) {
    wrote = write_synced(temporary, compressed, &error);
  } else {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(compressed.data()),
              static_cast<std::streamsize>(compressed.size()));
    out.flush();
    wrote = static_cast<bool>(out);
    error = "could not write " + temporary.string();
  }
  if (!wrote) throw std::runtime_error(error);

  if (file_exists(path)) {
    std::string old_name;
    if (file_name.size() >= 4 && file_name.compare(file_name.size() - 4, 4, ".dat") == 0)
      old_name = file_name.substr(0, file_name.size() - 4) + ".dat_old";
    else
      old_name = file_name + "_old";
    if (!rename_file(path, path.parent_path() / old_name, &error))
      throw std::runtime_error(path.string() + ": " + error);
  }
  if (!rename_file(temporary, path, &error)) throw std::runtime_error(error);
  if (durable) sync_folder(path);
}

struct TryDat {
  std::optional<Tag> tag;
  std::optional<DatIssue> issue;
};

TryDat try_read_dat(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) return {std::nullopt, DatIssue{DatIssueKind::Missing, ""}};
  std::vector<std::uint8_t> bytes = read_file_bytes(path);
  if (bytes.empty()) {
    std::ifstream test(path, std::ios::binary);
    if (!test) return {std::nullopt, DatIssue{DatIssueKind::Unreadable, "could not read file"}};
  }
  std::vector<std::uint8_t> raw;
  try {
    raw = compression_decode(Compression::Gzip, bytes, Limits::saved().max_bytes);
  } catch (...) {
    raw = bytes; // not a gzip envelope; try plain NBT
  }
  facile::core::nbt::Error parse_error;
  auto named = facile::core::nbt::read_named(raw, Limits::saved(), &parse_error);
  if (!named) return {std::nullopt, DatIssue{DatIssueKind::Unreadable, parse_error.reason}};
  return {named->tag, std::nullopt};
}

void restore_level_dat(const std::filesystem::path& dir) {
  const std::filesystem::path path = dir / "level.dat";
  if (read_dat(path)) return;
  if (file_exists(path))
    (void)rename_file(path, dir / ("level.dat_corrupted_" + backup_stamp()));
  const std::filesystem::path old = dir / "level.dat_old";
  if (read_dat(old)) (void)rename_file(old, path);
}

void back_up_unreadable_player(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) return;
  if (read_dat(path)) return;
  const std::string stem = path.filename().string();
  const std::string base =
      stem.size() >= 4 && stem.compare(stem.size() - 4, 4, ".dat") == 0
          ? stem.substr(0, stem.size() - 4)
          : stem;
  std::filesystem::copy_file(
      path, path.parent_path() / (base + "_corrupted_" + backup_stamp() + ".dat"), ec);
}

// ---- respawn ---------------------------------------------------------------

std::optional<RespawnPoint> read_respawn(const Tag& player) {
  const Tag* respawn = player.get("respawn");
  if (!respawn) return std::nullopt;
  const Tag* pos = respawn->get("pos");
  const auto* pos_list = pos ? pos->as_list() : nullptr;
  if (!pos_list || pos_list->size() != 3 || pos_list->front().type() != Type::IntArray) {
    // `pos` is an int array; check the variant directly.
  }
  std::array<std::int32_t, 3> p{};
  if (const auto* ints = respawn->get("pos"); ints && ints->type() == Type::IntArray) {
    const auto& v = std::get<std::vector<std::int32_t>>(ints->value);
    if (v.size() != 3) return std::nullopt;
    p = {v[0], v[1], v[2]};
  } else {
    return std::nullopt;
  }
  RespawnPoint out;
  out.pos = p;
  out.dimension = text(respawn->get("dimension")).value_or("minecraft:overworld");
  out.forced = number_bool(respawn->get("forced"), false);
  // `Details` yaw/pitch are floats; anything else is 0.
  if (respawn->get("yaw") && respawn->get("yaw")->type() == Type::Float)
    out.yaw = std::get<float>(respawn->get("yaw")->value);
  if (respawn->get("pitch") && respawn->get("pitch")->type() == Type::Float)
    out.pitch = std::get<float>(respawn->get("pitch")->value);
  return out;
}

Tag write_respawn(const RespawnPoint& saved) {
  Compound c;
  c["dimension"] = string_tag(saved.dimension);
  c["pos"] = Tag::int_array({saved.pos[0], saved.pos[1], saved.pos[2]});
  c["yaw"] = Tag::float_(saved.yaw);
  c["pitch"] = Tag::float_(saved.pitch);
  c["forced"] = byte_tag(saved.forced);
  return Tag::compound(std::move(c));
}

// ---- effects ---------------------------------------------------------------

SavedEffect read_effect(const Tag& e, const std::string& id) {
  auto get = [&](const char* key) { return number(e.get(key)); };
  SavedEffect out;
  out.id = id;
  out.duration = static_cast<std::int32_t>(get("duration").value_or(0));
  // `ExtraCodecs.UNSIGNED_BYTE`: a signed NBT byte maps back to 0..=255.
  const Tag* amp = e.get("amplifier");
  if (amp && amp->type() == Type::Byte)
    out.amplifier = static_cast<std::int32_t>(static_cast<std::uint8_t>(std::get<std::int8_t>(amp->value)));
  else
    out.amplifier = static_cast<std::int32_t>(get("amplifier").value_or(0));
  out.ambient = number_bool(e.get("ambient"), false);
  if (const Tag* sp = e.get("show_particles")) {
    out.particles = number_bool(sp, true);
  } else {
    out.particles = true;
  }
  // `show_icon` defaults to `show_particles`.
  if (const Tag* icon = e.get("show_icon"))
    out.icon = number_bool(icon, out.particles);
  else
    out.icon = out.particles;
  if (const Tag* hidden = e.get("hidden_effect")) {
    if (hidden->type() == Type::Compound) out.hidden = std::make_shared<SavedEffect>(read_effect(*hidden, id));
  }
  return out;
}

void effect_details(const SavedEffect& e, Compound& out) {
  out["duration"] = Tag::int_(e.duration);
  if (e.amplifier != 0) {
    int clamped = std::clamp(e.amplifier, 0, 255);
    out["amplifier"] = Tag::byte(static_cast<std::int8_t>(clamped));
  }
  if (e.ambient) out["ambient"] = Tag::byte(1);
  if (!e.particles) out["show_particles"] = Tag::byte(0);
  out["show_icon"] = byte_tag(e.icon);
  if (e.hidden) {
    Compound hidden;
    effect_details(*e.hidden, hidden);
    out["hidden_effect"] = Tag::compound(std::move(hidden));
  }
}

// ---- items -----------------------------------------------------------------

std::optional<PlayerItem> item_from_nbt(const Tag& tag) {
  auto id_text = text(tag.get("id"));
  if (!id_text) return std::nullopt;
  auto id = parse_identifier(*id_text);
  if (!id) return std::nullopt;
  if (*id == "minecraft:air") return std::nullopt;

  std::optional<std::int64_t> count_raw = number(tag.get("count"));
  if (!count_raw) count_raw = number(tag.get("Count"));
  std::uint32_t count = 1;
  if (count_raw && *count_raw >= 1 && *count_raw <= 99) count = static_cast<std::uint32_t>(*count_raw);

  std::uint32_t damage = 0;
  const Tag* components = tag.get("components");
  if (components && components->type() == Type::Compound) {
    if (const Tag* d = components->get("minecraft:damage")) {
      if (auto n = number(d); n && *n > 0)
        damage = static_cast<std::uint32_t>(std::min<std::int64_t>(*n, 0xFFFFFFFFLL));
    }
  }

  PlayerItem item;
  item.id = *id;
  item.count = count;
  item.damage = damage;
  item.raw = tag;
  return item;
}

Tag encode_item(const PlayerItem& item) {
  Compound out;
  if (const auto* c = item.raw.as_compound()) out = *c;
  // Write id, count and `minecraft:damage` from the typed fields; drop the
  // legacy keys; keep every other component unchanged.
  out.erase("Slot");
  out.erase("Count");
  out.erase("Damage");
  out["id"] = string_tag(item.id);
  out["count"] = Tag::int_(static_cast<std::int32_t>(item.count));
  Compound components;
  if (const Tag* existing = (out.count("components") ? &out["components"] : nullptr);
      existing && existing->type() == Type::Compound)
    components = *existing->as_compound();
  if (item.damage > 0)
    components["minecraft:damage"] = Tag::int_(static_cast<std::int32_t>(item.damage));
  else
    components.erase("minecraft:damage");
  if (components.empty())
    out.erase("components");
  else
    out["components"] = Tag::compound(std::move(components));
  return Tag::compound(std::move(out));
}

std::array<std::optional<PlayerItem>, 27> decode_items(const Tag* tag) {
  std::array<std::optional<PlayerItem>, 27> slots{};
  const auto* list = tag ? tag->as_list() : nullptr;
  if (!list) return slots;
  for (const Tag& it : *list) {
    std::uint8_t slot = 0;
    if (auto n = number(it.get("Slot"))) slot = static_cast<std::uint8_t>(*n);
    if (slot < slots.size()) slots[slot] = item_from_nbt(it);
  }
  return slots;
}

Tag encode_items(const std::array<std::optional<PlayerItem>, 27>& slots) {
  List list;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (!slots[i]) continue;
    Compound with_slot = *encode_item(*slots[i]).as_compound();
    with_slot["Slot"] = Tag::byte(static_cast<std::int8_t>(i));
    list.push_back(Tag::compound(std::move(with_slot)));
  }
  return Tag::list(std::move(list));
}

} // namespace

// ---- UUIDs -----------------------------------------------------------------

std::string uuid_text(const Uuid& uuid) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(36);
  for (int i = 0; i < 4; ++i) {
    std::uint32_t word = static_cast<std::uint32_t>(uuid.words[i]);
    for (int shift = 28; shift >= 0; shift -= 4) out.push_back(hex[(word >> shift) & 0xF]);
  }
  // 8-4-4-4-12
  return out.substr(0, 8) + "-" + out.substr(8, 4) + "-" + out.substr(12, 4) + "-" +
         out.substr(16, 4) + "-" + out.substr(20, 12);
}

std::optional<Uuid> uuid_from_text(std::string_view text_in) {
  std::string hex;
  hex.reserve(32);
  for (unsigned char b : text_in) {
    if (b == '-') continue;
    bool digit = (b >= '0' && b <= '9');
    bool lower = (b >= 'a' && b <= 'f');
    bool upper = (b >= 'A' && b <= 'F');
    if (!digit && !lower && !upper) return std::nullopt;
    if (hex.size() >= 32) return std::nullopt;
    hex.push_back(static_cast<char>(b));
  }
  if (hex.size() != 32) return std::nullopt;
  auto nibble = [](char c) -> unsigned {
    if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a') + 10;
    return static_cast<unsigned>(c - 'A') + 10;
  };
  Uuid out;
  for (int i = 0; i < 4; ++i) {
    std::uint32_t word = 0;
    for (int j = 0; j < 8; ++j) word = (word << 4) | nibble(hex[i * 8 + j]);
    out.words[i] = static_cast<std::int32_t>(word);
  }
  return out;
}

namespace {

int process_id() {
#ifdef _WIN32
  return static_cast<int>(GetCurrentProcessId());
#else
  return static_cast<int>(::getpid());
#endif
}

std::uint64_t split_mix64(std::atomic<std::uint64_t>& state) {
  std::uint64_t z = state.fetch_add(0x9E3779B97F4A7C15ULL, std::memory_order_relaxed) +
                    0x9E3779B97F4A7C15ULL;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

} // namespace

Uuid random_uuid() {
  static std::atomic<std::uint64_t> next = [] {
    std::uint64_t t =
        static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    return t ^ (static_cast<std::uint64_t>(process_id()) << 32);
  }();
  std::uint64_t a = split_mix64(next);
  std::uint64_t b = split_mix64(next);
  a = (a & ~0xF000ULL) | 0x4000ULL;
  b = (b & ~0xC000000000000000ULL) | 0x8000000000000000ULL;
  Uuid out;
  out.words[0] = static_cast<std::int32_t>(a >> 32);
  out.words[1] = static_cast<std::int32_t>(a);
  out.words[2] = static_cast<std::int32_t>(b >> 32);
  out.words[3] = static_cast<std::int32_t>(b);
  return out;
}

Uuid insecure_uuid(facile::core::LegacyRandom& random) {
  std::int64_t most = (random.next_long() & -61441LL) | 16384LL;
  std::int64_t least = (random.next_long() & 4611686018427387903LL) | std::numeric_limits<std::int64_t>::min();
  Uuid out;
  out.words[0] = static_cast<std::int32_t>(static_cast<std::uint32_t>(most >> 32));
  out.words[1] = static_cast<std::int32_t>(static_cast<std::uint32_t>(most));
  out.words[2] = static_cast<std::int32_t>(static_cast<std::uint32_t>(least >> 32));
  out.words[3] = static_cast<std::int32_t>(static_cast<std::uint32_t>(least));
  return out;
}

Tag uuid_tag(const Uuid& uuid) { return Tag::int_array({uuid.words.begin(), uuid.words.end()}); }

std::optional<Uuid> uuid_from_tag(const Tag* tag) {
  if (!tag) return std::nullopt;
  if (tag->type() == Type::IntArray) {
    const auto& v = std::get<std::vector<std::int32_t>>(tag->value);
    if (v.size() != 4) return std::nullopt;
    return Uuid{{v[0], v[1], v[2], v[3]}};
  }
  if (tag->type() == Type::String) return uuid_from_text(std::get<std::string>(tag->value));
  return std::nullopt;
}

// ---- .dat ------------------------------------------------------------------

std::optional<Tag> read_dat(const std::filesystem::path& path) { return try_read_dat(path).tag; }

std::optional<Tag> read_level_dat(const std::filesystem::path& dir) {
  if (auto v = read_dat(dir / "level.dat")) return v;
  return read_dat(dir / "level.dat_old");
}

std::optional<DatIssue> level_dat_issue(const std::filesystem::path& dir, bool old) {
  auto t = try_read_dat(dir / (old ? "level.dat_old" : "level.dat"));
  if (t.issue) return t.issue;
  if (const Tag* data = t.tag ? t.tag->get("Data") : nullptr;
      data && data->type() == Type::Compound)
    return std::nullopt;
  return DatIssue{DatIssueKind::Unreadable, "Invalid root tag"};
}

std::optional<DatIssue> level_data_needs_recovery(const std::filesystem::path& world) {
  auto issue = level_dat_issue(world, false);
  if (!issue) return std::nullopt;
  if (issue->kind == DatIssueKind::Missing && !file_exists(world / "level.dat_old"))
    return std::nullopt;
  return issue;
}

bool restore_level_data_from_old(const std::filesystem::path& dir) {
  const std::filesystem::path current = dir / "level.dat";
  const std::filesystem::path latest = dir / "level.dat_old";
  const std::filesystem::path backup = dir / ("level.dat_corrupted_" + backup_stamp());
  if (file_exists(current) && !rename_file(current, backup)) return false;
  if (!rename_file(latest, current)) {
    if (file_exists(backup)) (void)rename_file(backup, current);
    return false;
  }
  return true;
}

bool fall_back_to_level_dat_old(const std::filesystem::path& world) {
  return level_dat_issue(world, false).has_value() && file_exists(world / "level.dat_old") &&
         !level_dat_issue(world, true).has_value() && restore_level_data_from_old(world);
}

void write_dat(const std::filesystem::path& path, Tag tag) { write_dat_as(path, std::move(tag), false); }

void write_dat_durable(const std::filesystem::path& path, Tag tag) {
  write_dat_as(path, std::move(tag), true);
}

void write_durable(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
  create_parent(path);
  const std::string file_name = path.filename().string();
  const std::filesystem::path temporary = path.parent_path() / (file_name + "_new");
  std::string error;
  if (!write_synced(temporary, bytes, &error)) throw std::runtime_error(error);
  if (!rename_file(temporary, path, &error)) throw std::runtime_error(error);
  sync_folder(path);
}

std::filesystem::path saved_data_path(const std::filesystem::path& world, std::string_view name) {
  return world / "data" / "minecraft" / (std::string(name) + ".dat");
}

std::optional<Tag> read_saved_data(const std::filesystem::path& world, std::string_view name) {
  auto root = read_dat(saved_data_path(world, name));
  if (!root) return std::nullopt;
  if (const Tag* data = root->get("data")) return *data;
  return std::nullopt;
}

void write_saved_data(const std::filesystem::path& world, std::string_view name, Tag data) {
  Compound root;
  root["data"] = std::move(data);
  root["DataVersion"] = Tag::int_(kDataVersion);
  write_dat(saved_data_path(world, name), Tag::compound(std::move(root)));
}

std::filesystem::path dimension_dir(const std::filesystem::path& world, std::string_view dimension) {
  std::string_view ns = "minecraft", path = dimension;
  if (auto colon = dimension.find(':'); colon != std::string_view::npos) {
    ns = dimension.substr(0, colon);
    path = dimension.substr(colon + 1);
  }
  return world / "dimensions" / std::string(ns) / std::string(path);
}

#ifdef _WIN32
inline constexpr std::uint32_t kSessionLockOffset = 0x7FFFFFFFu; // lock a byte past the body
#endif

// ---- session.lock ----------------------------------------------------------

SessionLock::SessionLock(SessionLock&& other) noexcept : handle_(other.handle_) {
  other.handle_ = -1;
}

SessionLock& SessionLock::operator=(SessionLock&& other) noexcept {
  if (this != &other) {
    this->~SessionLock();
    handle_ = other.handle_;
    other.handle_ = -1;
  }
  return *this;
}

SessionLock::~SessionLock() {
  if (handle_ < 0) return;
#ifdef _WIN32
  HANDLE h = reinterpret_cast<HANDLE>(handle_);
  OVERLAPPED ov{};
  ov.Offset = kSessionLockOffset;
  UnlockFileEx(h, 0, 1, 0, &ov);
  CloseHandle(h);
#else
  ::flock(static_cast<int>(handle_), LOCK_UN);
  ::close(static_cast<int>(handle_));
#endif
  handle_ = -1;
}

std::optional<SessionLock> SessionLock::acquire(const std::filesystem::path& world,
                                                 std::string* error) {
  std::error_code ec;
  std::filesystem::create_directories(world, ec);
  if (ec) {
    if (error) *error = ec.message();
    return std::nullopt;
  }
  const std::filesystem::path path = world / "session.lock";
#ifdef _WIN32
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    if (error) *error = world.string() + " is already open in another instance";
    return std::nullopt;
  }
  OVERLAPPED ov{};
  ov.Offset = kSessionLockOffset; // lock a byte past the body, leaving the snowman readable
  if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
    if (error) *error = world.string() + " is already open in another instance";
    CloseHandle(h);
    return std::nullopt;
  }
  // `set_len(0)`, then write the UTF-16BE snowman and flush.
  SetFilePointer(h, 0, nullptr, FILE_BEGIN);
  SetEndOfFile(h);
  const unsigned char snowman[2] = {0x26, 0x03};
  DWORD written = 0;
  if (!WriteFile(h, snowman, 2, &written, nullptr) || written != 2 || !FlushFileBuffers(h)) {
    OVERLAPPED unlock{};
    unlock.Offset = kSessionLockOffset;
    UnlockFileEx(h, 0, 1, 0, &unlock);
    CloseHandle(h);
    if (error) *error = "could not write session.lock";
    return std::nullopt;
  }
  return SessionLock(reinterpret_cast<std::intptr_t>(h));
#else
  int fd = ::open(path.c_str(), O_RDWR | O_CREAT, 0666);
  if (fd < 0) {
    if (error) *error = std::strerror(errno);
    return std::nullopt;
  }
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    if (error) *error = world.string() + " is already open in another instance";
    ::close(fd);
    return std::nullopt;
  }
  if (::ftruncate(fd, 0) != 0) { /* best effort */ }
  const unsigned char snowman[2] = {0x26, 0x03};
  ssize_t w = ::write(fd, snowman, 2);
  (void)w;
  return SessionLock(fd);
#endif
}

bool SessionLock::is_locked(const std::filesystem::path& world) {
  const std::filesystem::path path = world / "session.lock";
#ifdef _WIN32
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD code = GetLastError();
    return code == ERROR_ACCESS_DENIED || code == ERROR_SHARING_VIOLATION;
  }
  OVERLAPPED ov{};
  ov.Offset = kSessionLockOffset;
  if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
    DWORD code = GetLastError();
    CloseHandle(h);
    return code == ERROR_LOCK_VIOLATION;
  }
  OVERLAPPED unlock{};
  unlock.Offset = kSessionLockOffset;
  UnlockFileEx(h, 0, 1, 0, &unlock);
  CloseHandle(h);
  return false;
#else
  int fd = ::open(path.c_str(), O_RDWR);
  if (fd < 0) return errno == EACCES;
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    ::close(fd);
    return true; // EWOULDBLOCK
  }
  ::flock(fd, LOCK_UN);
  ::close(fd);
  return false;
#endif
}

// ---- game rules ------------------------------------------------------------

std::optional<std::int32_t> default_game_rule(std::string_view name) {
  for (const auto& rule : kGameRules)
    if (rule.name == name) return rule.default_value;
  return std::nullopt;
}

bool is_int_game_rule(std::string_view name) {
  for (auto rule : kIntGameRules)
    if (rule == name) return true;
  return false;
}

// ---- world presets ---------------------------------------------------------

std::string_view world_preset_id(WorldPreset preset) {
  switch (preset) {
    case WorldPreset::Normal: return "minecraft:normal";
    case WorldPreset::Flat: return "minecraft:flat";
    case WorldPreset::LargeBiomes: return "minecraft:large_biomes";
    case WorldPreset::Amplified: return "minecraft:amplified";
    case WorldPreset::SingleBiomeSurface: return "minecraft:single_biome_surface";
    case WorldPreset::Debug: return "minecraft:debug_all_block_states";
  }
  return "minecraft:normal";
}

std::optional<WorldPreset> world_preset_from_id(std::string_view id) {
  for (auto p : kWorldPresets)
    if (world_preset_id(p) == id) return p;
  if (world_preset_id(WorldPreset::Debug) == id) return WorldPreset::Debug;
  return std::nullopt;
}

std::string_view world_preset_label(WorldPreset preset) {
  switch (preset) {
    case WorldPreset::Normal: return "generator.minecraft.normal";
    case WorldPreset::Flat: return "generator.minecraft.flat";
    case WorldPreset::LargeBiomes: return "generator.minecraft.large_biomes";
    case WorldPreset::Amplified: return "generator.minecraft.amplified";
    case WorldPreset::SingleBiomeSurface: return "generator.minecraft.single_biome_surface";
    case WorldPreset::Debug: return "generator.minecraft.debug_all_block_states";
  }
  return "generator.minecraft.normal";
}

WorldPreset world_preset_next(WorldPreset preset) {
  int index = 0;
  for (std::size_t i = 0; i < kWorldPresets.size(); ++i)
    if (kWorldPresets[i] == preset) index = static_cast<int>(i);
  return kWorldPresets[(static_cast<std::size_t>(index) + 1) % kWorldPresets.size()];
}

WorldPreset world_preset_prev(WorldPreset preset) {
  int index = 0;
  for (std::size_t i = 0; i < kWorldPresets.size(); ++i)
    if (kWorldPresets[i] == preset) index = static_cast<int>(i);
  return kWorldPresets[(static_cast<std::size_t>(index) + kWorldPresets.size() - 1) % kWorldPresets.size()];
}

WorldPreset world_preset_of_generator(const Tag& generator) {
  if (text(generator.get("type")).value_or("") == "minecraft:flat") return WorldPreset::Flat;
  if (text(generator.get("type")).value_or("") == "minecraft:debug") return WorldPreset::Debug;
  const Tag* source = generator.get("biome_source");
  bool fixed = source && text(source->get("type")).value_or("") == "minecraft:fixed";
  auto settings = text(generator.get("settings"));
  if (settings == "minecraft:large_biomes") return WorldPreset::LargeBiomes;
  if (settings == "minecraft:amplified") return WorldPreset::Amplified;
  if (settings == "minecraft:overworld" && fixed) return WorldPreset::SingleBiomeSurface;
  return WorldPreset::Normal;
}

std::optional<Tag> world_gen_settings(const std::filesystem::path& world) {
  if (auto saved = read_saved_data(world, "world_gen_settings")) return saved;
  auto root = read_dat(world / "level.dat");
  if (!root) return std::nullopt;
  const Tag* data = root->get("Data");
  if (!data) return std::nullopt;
  if (const Tag* settings = data->get("WorldGenSettings")) return *settings;
  return std::nullopt;
}

std::optional<WorldGen> read_world_gen(const std::filesystem::path& world) {
  auto settings = world_gen_settings(world);
  if (!settings) return std::nullopt;
  auto flag = [&](const char* key, bool fallback) {
    auto n = number(settings->get(key));
    return n ? (*n != 0) : fallback;
  };
  const Tag* generator = nullptr;
  if (const Tag* dimensions = settings->get("dimensions"))
    if (const Tag* overworld = dimensions->get("minecraft:overworld"))
      generator = overworld->get("generator");
  WorldGen out;
  out.preset = generator ? world_preset_of_generator(*generator) : WorldPreset::Normal;
  out.structures = flag("generate_structures", true);
  out.bonus_chest = flag("bonus_chest", false);
  return out;
}

std::string_view saved_world_preset(const std::filesystem::path& world) {
  auto settings = world_gen_settings(world);
  const Tag* generator = nullptr;
  if (settings)
    if (const Tag* dimensions = settings->get("dimensions"))
      if (const Tag* overworld = dimensions->get("minecraft:overworld"))
        generator = overworld->get("generator");
  std::string noise;
  bool fixed_biome = false;
  if (generator) {
    if (auto s = text(generator->get("settings"))) noise = *s;
    if (const Tag* source = generator->get("biome_source"))
      fixed_biome = text(source->get("type")).value_or("") == "minecraft:fixed";
  }
  if (noise == "minecraft:amplified") return "minecraft:amplified";
  if (noise == "minecraft:large_biomes") return "minecraft:large_biomes";
  if (noise == "minecraft:overworld" && fixed_biome) return "minecraft:single_biome_surface";
  return "minecraft:normal";
}

namespace {

Tag flat_layer(const char* block, std::int32_t height) {
  Compound c;
  c["block"] = string_tag(block);
  c["height"] = Tag::int_(height);
  return Tag::compound(std::move(c));
}

Tag classic_flat() {
  Compound c;
  c["biome"] = string_tag("minecraft:plains");
  c["features"] = Tag::byte(0);
  c["lakes"] = Tag::byte(0);
  List layers;
  layers.push_back(flat_layer("minecraft:bedrock", 1));
  layers.push_back(flat_layer("minecraft:dirt", 2));
  layers.push_back(flat_layer("minecraft:grass_block", 1));
  c["layers"] = Tag::list(std::move(layers));
  List overrides;
  overrides.push_back(string_tag("minecraft:strongholds"));
  overrides.push_back(string_tag("minecraft:villages"));
  c["structure_overrides"] = Tag::list(std::move(overrides));
  return Tag::compound(std::move(c));
}

Tag dimension(const std::string& kind, const std::string& settings, Tag source) {
  Compound generator;
  generator["type"] = string_tag("minecraft:noise");
  generator["settings"] = string_tag(settings);
  generator["biome_source"] = std::move(source);
  Compound c;
  c["type"] = string_tag(kind);
  c["generator"] = Tag::compound(std::move(generator));
  return Tag::compound(std::move(c));
}

Tag preset_source(const std::string& p) {
  Compound c;
  c["type"] = string_tag("minecraft:multi_noise");
  c["preset"] = string_tag(p);
  return Tag::compound(std::move(c));
}

} // namespace

void write_world_gen_settings(const std::filesystem::path& dir, std::int64_t seed, WorldGen options) {
  write_world_gen_settings_with(dir, seed, options, std::nullopt, "minecraft:plains");
}

void write_world_gen_settings_with(const std::filesystem::path& dir, std::int64_t seed,
                                   WorldGen options, std::optional<Tag> flat_settings,
                                   std::string_view single_biome) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);

  Tag overworld;
  switch (options.preset) {
    case WorldPreset::Flat: {
      Compound generator;
      generator["type"] = string_tag("minecraft:flat");
      generator["settings"] = flat_settings ? *flat_settings : classic_flat();
      Compound flat;
      flat["type"] = string_tag("minecraft:overworld");
      flat["generator"] = Tag::compound(std::move(generator));
      overworld = Tag::compound(std::move(flat));
      break;
    }
    case WorldPreset::LargeBiomes:
      overworld = dimension("minecraft:overworld", "minecraft:large_biomes",
                            preset_source("minecraft:overworld"));
      break;
    case WorldPreset::Amplified:
      overworld = dimension("minecraft:overworld", "minecraft:amplified",
                            preset_source("minecraft:overworld"));
      break;
    case WorldPreset::SingleBiomeSurface: {
      Compound source;
      source["type"] = string_tag("minecraft:fixed");
      source["biome"] = string_tag(std::string(single_biome));
      overworld = dimension("minecraft:overworld", "minecraft:overworld",
                            Tag::compound(std::move(source)));
      break;
    }
    case WorldPreset::Normal:
      overworld = dimension("minecraft:overworld", "minecraft:overworld",
                            preset_source("minecraft:overworld"));
      break;
    case WorldPreset::Debug: {
      Compound generator;
      generator["type"] = string_tag("minecraft:debug");
      Compound flat;
      flat["type"] = string_tag("minecraft:overworld");
      flat["generator"] = Tag::compound(std::move(generator));
      overworld = Tag::compound(std::move(flat));
      break;
    }
  }

  Compound dimensions;
  dimensions["minecraft:overworld"] = overworld;
  dimensions["minecraft:the_nether"] =
      dimension("minecraft:the_nether", "minecraft:nether", preset_source("minecraft:nether"));
  {
    Compound source;
    source["type"] = string_tag("minecraft:the_end");
    dimensions["minecraft:the_end"] =
        dimension("minecraft:the_end", "minecraft:end", Tag::compound(std::move(source)));
  }

  Compound data;
  data["seed"] = Tag::long_(seed);
  data["generate_structures"] = byte_tag(options.structures);
  data["bonus_chest"] = byte_tag(options.bonus_chest);
  data["dimensions"] = Tag::compound(std::move(dimensions));
  write_saved_data(dir, "world_gen_settings", Tag::compound(std::move(data)));
}

// ---- recipe book -----------------------------------------------------------

namespace {
struct BookKeys {
  const char* open;
  const char* filter;
};
inline constexpr std::array<BookKeys, 4> kBookKeys = {{
    {"isGuiOpen", "isFilteringCraftable"},
    {"isFurnaceGuiOpen", "isFurnaceFilteringCraftable"},
    {"isBlastingFurnaceGuiOpen", "isBlastingFurnaceFilteringCraftable"},
    {"isSmokerGuiOpen", "isSmokerFilteringCraftable"},
}};
} // namespace

RecipeBook RecipeBook::read(const Tag* tag) {
  RecipeBook out;
  if (!tag) return out;
  const auto* recipes = tag->get("recipes");
  const auto* displayed = tag->get("toBeDisplayed");
  if (!recipes || !displayed || recipes->type() != Type::List || displayed->type() != Type::List)
    return out; // `ServerRecipeBook.loadUntrusted` needs both lists
  auto qualify = [](std::string id) {
    return id.find(':') != std::string::npos ? id : "minecraft:" + id;
  };
  auto ids = [&](const Tag* t) {
    std::set<std::string> set;
    for (const Tag& v : *t->as_list())
      if (auto s = text(&v)) set.insert(qualify(*s));
    return set;
  };
  out.recipes = ids(recipes);
  out.to_be_displayed = ids(displayed);
  for (std::size_t i = 0; i < 4; ++i) {
    out.open[i] = number_bool(tag->get(kBookKeys[i].open), false);
    out.filtering[i] = number_bool(tag->get(kBookKeys[i].filter), false);
  }
  return out;
}

Tag RecipeBook::write() const {
  Compound c;
  for (std::size_t i = 0; i < 4; ++i) {
    if (open[i]) c[kBookKeys[i].open] = Tag::byte(1);
    if (filtering[i]) c[kBookKeys[i].filter] = Tag::byte(1);
  }
  c["recipes"] = strings_tag(std::vector<std::string>(recipes.begin(), recipes.end()));
  c["toBeDisplayed"] =
      strings_tag(std::vector<std::string>(to_be_displayed.begin(), to_be_displayed.end()));
  return Tag::compound(std::move(c));
}

// ---- difficulty ------------------------------------------------------------

namespace {
inline constexpr std::array<std::string_view, 4> kDifficulties = {"peaceful", "easy", "normal", "hard"};
}

int difficulty_from_name(std::string_view name) {
  for (std::size_t i = 0; i < kDifficulties.size(); ++i)
    if (kDifficulties[i] == name) return static_cast<int>(i);
  return 2;
}

std::string_view difficulty_name(int id) {
  if (id >= 0 && id < 4) return kDifficulties[static_cast<std::size_t>(id)];
  return kDifficulties[2];
}

// ---- Level -----------------------------------------------------------------

namespace {

void read_root_into(Level& level, const Tag& root, const std::filesystem::path& dir) {
  const Tag* data = root.get("Data");
  if (!data) return;
  auto n = [&](const Tag* t) { return number(t).value_or(0); };
  level.name = text(data->get("LevelName")).value_or("World");
  level.creative = n(data->get("GameType")) == 1;
  level.game_mode = static_cast<std::int32_t>(n(data->get("GameType")));
  level.time = n(data->get("Time"));
  level.health = 20;
  level.food = 20;
  level.saturation = 5;
  level.dimension = "minecraft:overworld";
  level.difficulty = "normal";

  // 26.3: spawn {pos, dimension, yaw, pitch}; older: SpawnX/Y/Z.
  if (const Tag* spawn = data->get("spawn"))
    if (const Tag* pos = spawn->get("pos"); pos && pos->type() == Type::IntArray) {
      const auto& v = std::get<std::vector<std::int32_t>>(pos->value);
      if (v.size() == 3) level.world_spawn = std::array<std::int32_t, 3>{v[0], v[1], v[2]};
    }
  if (!level.world_spawn && data->get("SpawnX")) {
    level.world_spawn = std::array<std::int32_t, 3>{
        static_cast<std::int32_t>(n(data->get("SpawnX"))),
        static_cast<std::int32_t>(n(data->get("SpawnY"))),
        static_cast<std::int32_t>(n(data->get("SpawnZ")))};
  }
  if (const Tag* spawn = data->get("spawn")) {
    const Tag* yaw = spawn->get("yaw");
    const Tag* pitch = spawn->get("pitch");
    level.world_spawn_angle[0] = yaw && yaw->type() == Type::Float ? std::get<float>(yaw->value) : 0.0f;
    level.world_spawn_angle[1] =
        pitch && pitch->type() == Type::Float ? std::get<float>(pitch->value) : 0.0f;
  }

  if (const Tag* d = data->get("difficulty_settings")) {
    level.difficulty = text(d->get("difficulty")).value_or("normal");
    level.hardcore = n(d->get("hardcore")) != 0;
    level.difficulty_locked = n(d->get("locked")) != 0;
  }
  level.allow_commands = n(data->get("allowCommands")) != 0;

  if (const Tag* flags = data->get("enabled_features"); flags && flags->type() == Type::List)
    level.enabled_features = read_strings(flags);

  if (const Tag* packs = data->get("DataPacks")) {
    auto ids = [&](const char* key) { return read_strings(packs->get(key)); };
    level.data_packs = std::make_pair(ids("Enabled"), ids("Disabled"));
  }

  // Game rules: defaults, then data/minecraft/game_rules.dat.
  for (const auto& rule : kGameRules) level.game_rules[std::string(rule.name)] = rule.default_value;
  if (auto saved = read_saved_data(dir, "game_rules"); saved && saved->type() == Type::Compound) {
    for (const auto& [key, value] : *saved->as_compound()) {
      std::string name = key;
      if (name.rfind("minecraft:", 0) == 0) name = name.substr(10);
      if (auto v = number(&value)) level.game_rules[name] = static_cast<std::int32_t>(*v);
    }
  }
  bool minecarts = std::find(level.enabled_features.begin(), level.enabled_features.end(),
                             std::string(kMinecartImprovements)) != level.enabled_features.end();
  if (minecarts) {
    std::int32_t& value = level.game_rules[std::string(kMaxMinecartSpeedRule)];
    // `or_insert` keeps an existing value; then range-checked.
    if (auto it = level.game_rules.find(std::string(kMaxMinecartSpeedRule)); it != level.game_rules.end()) {
      if (it->second < kMaxMinecartSpeedMin || it->second > kMaxMinecartSpeedMax)
        it->second = kMaxMinecartSpeedDefault;
    }
    (void)value;
  } else {
    level.game_rules.erase(std::string(kMaxMinecartSpeedRule));
  }

  // Seed: world_gen_settings.dat (26.3) or Data.WorldGenSettings.
  std::optional<std::int64_t> seed;
  if (auto wgs = read_saved_data(dir, "world_gen_settings"))
    if (auto v = number(wgs->get("seed"))) seed = *v;
  if (!seed)
    if (const Tag* wgs = data->get("WorldGenSettings"))
      if (auto v = number(wgs->get("seed"))) seed = *v;
  level.seed = seed.value_or(0);

  // Day time: the overworld clock (26.3) or Data.DayTime.
  std::optional<std::int64_t> day;
  if (auto clocks = read_saved_data(dir, "world_clocks"))
    if (const Tag* ow = clocks->get("minecraft:overworld"))
      if (auto v = number(ow->get("total_ticks"))) day = *v;
  if (!day)
    if (auto v = number(data->get("DayTime"))) day = *v;
  level.day_time = day.value_or(level.time);

  if (auto clocks = read_saved_data(dir, "world_clocks"))
    if (const Tag* end = clocks->get("minecraft:the_end"))
      if (auto v = number(end->get("total_ticks"))) level.end_clock = *v;

  // Weather: data/minecraft/weather.dat, or the legacy level.dat keys.
  auto weather = read_saved_data(dir, "weather");
  auto w = [&](const char* new_key, const char* old_key) -> std::int64_t {
    if (weather)
      if (auto v = number(weather->get(new_key))) return *v;
    if (auto v = number(data->get(old_key))) return *v;
    return 0;
  };
  level.weather.clear_time = static_cast<std::int32_t>(w("clear_weather_time", "clearWeatherTime"));
  level.weather.rain_time = static_cast<std::int32_t>(w("rain_time", "rainTime"));
  level.weather.thunder_time = static_cast<std::int32_t>(w("thunder_time", "thunderTime"));
  level.weather.raining = w("raining", "raining") != 0;
  level.weather.thundering = w("thundering", "thundering") != 0;

  // The player: players/data/<singleplayer_uuid>.dat, or legacy Data.Player.
  auto uuid = uuid_from_tag(data->get("singleplayer_uuid"));
  const std::filesystem::path player_dir = dir / "players" / "data";
  std::optional<Tag> owner;
  if (uuid) {
    std::string name = uuid_text(*uuid);
    owner = read_dat(player_dir / (name + ".dat"));
    if (!owner) owner = read_dat(player_dir / (name + ".dat_old"));
  }
  level.singleplayer_file = owner.has_value();
  std::optional<Tag> player = owner;
  if (!player && data->get("Player")) player = *data->get("Player");
  std::optional<Uuid> player_uuid;
  if (player) player_uuid = uuid_from_tag(player->get("UUID"));
  level.player_uuid = player_uuid ? player_uuid : uuid;
  if (level.world_spawn)
    level.spawn = std::array<double, 3>{static_cast<double>((*level.world_spawn)[0]),
                                        static_cast<double>((*level.world_spawn)[1]),
                                        static_cast<double>((*level.world_spawn)[2])};
  if (player) level.read_player(*player);
  level.player_extra = player;
}

} // namespace

std::optional<Level> Level::read(const std::filesystem::path& dir) {
  auto root = read_level_dat(dir);
  if (!root || !root->get("Data")) return std::nullopt;
  Level level;
  read_root_into(level, *root, dir);
  return level;
}

std::optional<Level> Level::read_summary(const std::filesystem::path& dir) {
  auto root = read_dat(dir / "level.dat");
  if (!root || !root->get("Data")) return std::nullopt;
  Level level;
  read_root_into(level, *root, dir);
  return level;
}

void Level::read_player(const Tag& p) {
  player_impulse_grace.reset();
  player_fall_particles.reset();
  auto n = [&](const char* key) { return number(p.get(key)); };
  auto f = [&](const char* key) { return float_value(p.get(key)); };

  if (auto pos = read_doubles<3>(p.get("Pos"))) position = *pos;
  if (auto r = read_doubles<2>(p.get("Rotation"))) rotation = {static_cast<float>((*r)[0]), static_cast<float>((*r)[1])};
  motion = read_doubles<3>(p.get("Motion")).value_or(std::array<double, 3>{0, 0, 0});
  health = static_cast<float>(f("Health").value_or(20.0));
  absorption = static_cast<float>(f("AbsorptionAmount").value_or(0.0));
  food = static_cast<std::int32_t>(n("foodLevel").value_or(20));
  saturation = static_cast<float>(f("foodSaturationLevel").value_or(5.0));
  food_exhaustion = static_cast<float>(f("foodExhaustionLevel").value_or(0.0));
  food_tick_timer = static_cast<std::int32_t>(n("foodTickTimer").value_or(0));
  xp_level = static_cast<std::int32_t>(n("XpLevel").value_or(0));
  xp_progress = static_cast<float>(f("XpP").value_or(0.0));
  xp_total = static_cast<std::int32_t>(n("XpTotal").value_or(0));
  selected_slot = static_cast<std::int32_t>(n("SelectedItemSlot").value_or(0));
  fall_distance = f("fall_distance").value_or(0.0);
  on_ground = n("OnGround").value_or(0) != 0;
  fall_flying = n("FallFlying").value_or(0) != 0;
  seen_credits = n("seenCredits").value_or(0) != 0;
  post_effects.clear();
  if (const Tag* list = p.get("post_effects"); list && list->type() == Type::List)
    post_effects = read_strings(list);
  last_death.reset();
  if (const Tag* d = p.get("LastDeathLocation"))
    if (const Tag* pos = d->get("pos"); pos && pos->type() == Type::IntArray) {
      const auto& v = std::get<std::vector<std::int32_t>>(pos->value);
      if (v.size() >= 3)
        if (auto dim = text(d->get("dimension")))
          last_death = LastDeath{*dim, {v[0], v[1], v[2]}};
    }
  if (auto mode = n("playerGameType")) {
    creative = (*mode == 1);
    game_mode = static_cast<std::int32_t>(*mode);
  }
  if (auto mode = n("previousPlayerGameType"))
    previous_game_mode = static_cast<std::int32_t>(*mode);
  flying = p.get("abilities") && number_bool(p.get("abilities")->get("flying"), false);
  fly_speed.reset();
  if (const Tag* abilities = p.get("abilities"))
    if (auto speed = float_value(abilities->get("flySpeed"))) fly_speed = static_cast<float>(*speed);
  if (auto d = text(p.get("Dimension"))) dimension = *d;
  if (auto respawn = read_respawn(p)) respawn_elsewhere = *respawn;

  inventory.clear();
  if (const Tag* items = p.get("Inventory"); items && items->type() == Type::List) {
    for (const Tag& it : *items->as_list()) {
      std::uint8_t slot = 0;
      if (auto sn = number(it.get("Slot"))) slot = static_cast<std::uint8_t>(static_cast<std::int8_t>(*sn));
      if (slot == static_cast<std::uint8_t>(-106)) slot = 150; // legacy offhand
      auto stack = item_from_nbt(it);
      if (!stack) continue;
      stack->slot = slot;
      inventory.push_back(*stack);
    }
  }
  if (const Tag* eq = p.get("equipment")) {
    struct EqSlot { const char* name; std::uint8_t slot; };
    constexpr std::array<EqSlot, 5> kEquipment = {{
        {"feet", 100}, {"legs", 101}, {"chest", 102}, {"head", 103}, {"offhand", 150},
    }};
    for (const auto& e : kEquipment) {
      const Tag* tag = eq->get(e.name);
      auto stack = tag ? item_from_nbt(*tag) : std::nullopt;
      if (!stack) continue;
      inventory.erase(std::remove_if(inventory.begin(), inventory.end(),
                                     [&](const PlayerItem& i) { return i.slot == e.slot; }),
                      inventory.end());
      stack->slot = e.slot;
      inventory.push_back(*stack);
    }
  }
  ender_items = decode_items(p.get("EnderItems"));
  recipe_book = RecipeBook::read(p.get("recipeBook"));
  xp_seed = static_cast<std::int32_t>(n("XpSeed").value_or(0));

  active_effects.clear();
  if (const Tag* list = p.get("active_effects"); list && list->type() == Type::List)
    for (const Tag& e : *list->as_list())
      if (auto id = text(e.get("id")); id && !id->empty()) active_effects.push_back(read_effect(e, *id));

  root_vehicle.reset();
  if (const Tag* rv = p.get("RootVehicle")) root_vehicle = uuid_from_tag(rv->get("Attach"));
}

Tag Level::player_tag() const {
  Tag p = compound_or_empty(player_extra);
  for (const char* key : {"Inventory", "EnderItems", "equipment", "active_effects", "post_effects",
                          "Pos", "respawn", "recipeBook", "LastDeathLocation", "previousPlayerGameType"})
    erase(p, key);

  List player_inventory;
  Compound equipment;
  bool holds_selected = false;
  for (const PlayerItem& item : this->inventory) {
    Tag encoded = encode_item(item);
    const Compound& fields = *encoded.as_compound();
    if (item.slot <= 35) {
      Compound e = fields;
      e["Slot"] = Tag::byte(static_cast<std::int8_t>(item.slot));
      player_inventory.push_back(Tag::compound(std::move(e)));
    } else if (item.slot == 100) equipment["feet"] = encoded;
    else if (item.slot == 101) equipment["legs"] = encoded;
    else if (item.slot == 102) equipment["chest"] = encoded;
    else if (item.slot == 103) equipment["head"] = encoded;
    else if (item.slot == 150) equipment["offhand"] = encoded;
    if (static_cast<std::int32_t>(item.slot) == selected_slot && item.count > 0) holds_selected = true;
  }

  const std::int32_t mode = this->mode();
  const bool mode_creative = mode == 1;
  const bool spectator = mode == 3;

  // GameType.updatePlayerAbilities.
  std::optional<Tag> abilities_in;
  if (const Tag* a = p.get("abilities")) abilities_in = *a;
  Tag abilities = compound_or_empty(abilities_in);
  put(abilities, "invulnerable", byte_tag(mode_creative || spectator));
  put(abilities, "mayfly", byte_tag(mode_creative || spectator));
  put(abilities, "instabuild", byte_tag(mode_creative));
  put(abilities, "mayBuild", byte_tag(mode < 2));
  if (spectator) put(abilities, "flying", Tag::byte(1));
  else if (mode_creative) put(abilities, "flying", byte_tag(this->flying));
  else put(abilities, "flying", Tag::byte(0));
  if (auto* c = abilities.as_compound()) {
    if (!c->count("mayBuild")) (*c)["mayBuild"] = Tag::byte(1);
    if (fly_speed) (*c)["flySpeed"] = Tag::float_(*fly_speed);
    if (!c->count("flySpeed")) (*c)["flySpeed"] = Tag::float_(0.05f);
    if (!c->count("walkSpeed")) (*c)["walkSpeed"] = Tag::float_(0.1f);
    if (!c->count("flying")) (*c)["flying"] = Tag::byte(0);
  }

  // `current_impulse_context_reset_grace_time`, `spawn_extra_particles_on_fall`.
  Tag impulse_grace = player_impulse_grace ? Tag::int_(*player_impulse_grace)
                       : (p.get("current_impulse_context_reset_grace_time")
                              ? *p.get("current_impulse_context_reset_grace_time")
                              : Tag::int_(0));
  Tag fall_particles = player_fall_particles ? byte_tag(*player_fall_particles)
                       : (p.get("spawn_extra_particles_on_fall") ? *p.get("spawn_extra_particles_on_fall")
                                                                 : Tag::byte(0));

  Uuid uuid = player_uuid.value_or(Uuid{});

  // LivingEntity effect list.
  List effects;
  for (const SavedEffect& e : active_effects) {
    Compound c;
    c["id"] = string_tag(e.id);
    effect_details(e, c);
    effects.push_back(Tag::compound(std::move(c)));
  }

  Compound pmap = *p.as_compound();
  auto putk = [&](const std::string& key, Tag value) { pmap[key] = std::move(value); };

  putk("DataVersion", Tag::int_(kDataVersion));
  putk("UUID", uuid_tag(uuid));
  putk("Rotation", floats_tag(rotation));
  putk("Motion", doubles_tag(motion));
  putk("OnGround", byte_tag(on_ground));
  putk("fall_distance", Tag::double_(fall_distance));
  putk("FallFlying", byte_tag(fall_flying));
  putk("Health", Tag::float_(health));
  {
    Compound brain;
    brain["memories"] = Tag::compound();
    putk("Brain", Tag::compound(std::move(brain)));
  }
  putk("current_impulse_context_reset_grace_time", impulse_grace);
  putk("spawn_extra_particles_on_fall", fall_particles);
  putk("AbsorptionAmount", Tag::float_(absorption));
  putk("foodLevel", Tag::int_(food));
  putk("foodSaturationLevel", Tag::float_(saturation));
  putk("foodExhaustionLevel", Tag::float_(food_exhaustion));
  putk("foodTickTimer", Tag::int_(food_tick_timer));
  putk("XpLevel", Tag::int_(xp_level));
  putk("XpP", Tag::float_(xp_progress));
  putk("XpTotal", Tag::int_(xp_total));
  putk("SelectedItemSlot", Tag::int_(selected_slot));
  putk("XpSeed", Tag::int_(xp_seed));
  if (!active_effects.empty()) putk("active_effects", Tag::list(std::move(effects)));
  putk("playerGameType", Tag::int_(mode));
  putk("Inventory", Tag::list(std::move(player_inventory)));
  // EnderItems: `encode_items` writes present slots.
  putk("EnderItems", encode_items(ender_items));
  putk("recipeBook", recipe_book.write());
  putk("abilities", abilities);
  putk("Dimension", string_tag(dimension.empty() ? "minecraft:overworld" : dimension));

  // `LivingEntity` omits empty equipment and an empty effect list; holding a
  // selected item saves `equipment: {}`.
  if (holds_selected || !equipment.empty()) putk("equipment", Tag::compound(std::move(equipment)));

  if (position) putk("Pos", doubles_tag(*position));
  putk("seenCredits", byte_tag(seen_credits));
  putk("post_effects", strings_tag(post_effects));
  if (last_death) {
    Compound d;
    d["dimension"] = string_tag(last_death->dimension);
    d["pos"] = Tag::int_array({last_death->pos[0], last_death->pos[1], last_death->pos[2]});
    putk("LastDeathLocation", Tag::compound(std::move(d)));
  }
  // A respawn point other than the world spawn.
  if (respawn_elsewhere) {
    putk("respawn", write_respawn(*respawn_elsewhere));
  } else if (spawn) {
    std::array<std::int32_t, 3> block{static_cast<std::int32_t>(std::floor((*spawn)[0])),
                                      static_cast<std::int32_t>(std::floor((*spawn)[1])),
                                      static_cast<std::int32_t>(std::floor((*spawn)[2]))};
    if (!world_spawn || block != *world_spawn) {
      Compound r;
      r["dimension"] = string_tag("minecraft:overworld");
      r["pos"] = Tag::int_array({block[0], block[1], block[2]});
      r["yaw"] = Tag::float_(0.0f);
      r["pitch"] = Tag::float_(0.0f);
      r["forced"] = Tag::byte(1);
      putk("respawn", Tag::compound(std::move(r)));
    }
  }
  if (previous_game_mode) putk("previousPlayerGameType", Tag::int_(*previous_game_mode));

  // `LivingEntity`/`ServerPlayer` fields Horizon always saves.
  for (auto& [key, value] : std::initializer_list<std::pair<const char*, Tag>>{
           {"Air", Tag::short_(300)},
           {"Fire", Tag::short_(-20)},
           {"Invulnerable", Tag::byte(0)},
           {"PortalCooldown", Tag::int_(0)},
           {"Score", Tag::int_(0)},
           {"SleepTimer", Tag::short_(0)},
           {"XpSeed", Tag::int_(0)},
           {"seenCredits", Tag::byte(0)},
           {"HurtTime", Tag::short_(0)},
           {"DeathTime", Tag::short_(0)},
       }) {
    if (!pmap.count(key)) pmap[key] = value;
  }

  // `ServerPlayer.saveParentVehicle`.
  if (root_vehicle && !pmap.count("RootVehicle")) {
    Compound rv;
    rv["Attach"] = uuid_tag(*root_vehicle);
    pmap["RootVehicle"] = Tag::compound(std::move(rv));
  }

  return Tag::compound(std::move(pmap));
}

// ---- write -----------------------------------------------------------------

Uuid Level::ensure_player_uuid() {
  if (player_uuid) return *player_uuid;
  // `Mth.offlineUUID("Player")`: MD5("OfflinePlayer:Player"), version 3.
  facile::core::Md5 md5;
  std::string offline_name = "OfflinePlayer:Player";
  md5.update(reinterpret_cast<const std::uint8_t*>(offline_name.data()), offline_name.size());
  auto h = md5.finish();
  h[6] = static_cast<std::uint8_t>((h[6] & 0x0F) | 0x30);
  h[8] = static_cast<std::uint8_t>((h[8] & 0x3F) | 0x80);
  Uuid u;
  for (int i = 0; i < 4; ++i) {
    std::uint32_t word = (static_cast<std::uint32_t>(h[i * 4]) << 24) |
                         (static_cast<std::uint32_t>(h[i * 4 + 1]) << 16) |
                         (static_cast<std::uint32_t>(h[i * 4 + 2]) << 8) |
                         static_cast<std::uint32_t>(h[i * 4 + 3]);
    u.words[i] = static_cast<std::int32_t>(word);
  }
  player_uuid = u;
  return u;
}

std::int32_t Level::game_rule(std::string_view rule_name) const {
  if (auto it = game_rules.find(std::string(rule_name)); it != game_rules.end()) return it->second;
  if (auto d = default_game_rule(rule_name)) return *d;
  return 0;
}

std::int32_t Level::mode() const {
  if (creative) return 1;
  if (game_mode == 1) return 0;
  return std::clamp(game_mode, 0, 3);
}

void Level::set_difficulty(int id) { difficulty = std::string(difficulty_name(id % 4)); }

int Level::difficulty_value() const { return difficulty_from_name(difficulty); }

namespace {

void write_internal(Level& level, const std::filesystem::path& dir, bool write_player, bool upload) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  restore_level_dat(dir);

  std::optional<Tag> existing;
  if (auto root = read_dat(dir / "level.dat"))
    if (const Tag* data = root->get("Data"); data && data->type() == Type::Compound) existing = *data;

  bool legacy = existing && (existing->get("Player") || existing->get("WorldGenSettings"));

  Tag data = compound_or_empty(existing);
  for (const char* key :
       {"Player", "WorldGenSettings", "DayTime", "SpawnX", "SpawnY", "SpawnZ", "SpawnAngle",
        "clearWeatherTime", "rainTime", "thunderTime", "raining", "thundering", "Difficulty",
        "hardcore", "GameRules", "DimensionData", "WanderingTraderSpawnChance",
        "WanderingTraderSpawnDelay", "WanderingTraderId", "BorderCenterX", "BorderCenterZ",
        "BorderSize", "BorderSafeZone", "BorderWarningBlocks", "BorderWarningTime",
        "BorderSizeLerpTime", "BorderSizeLerpTarget", "BorderDamagePerBlock", "DifficultyLocked",
        "ScheduledEvents", "CustomBossEvents", "DragonFight"})
    erase(data, key);

  std::optional<Uuid> uuid;
  if (!upload) uuid = level.ensure_player_uuid();

  // A new world's first spawn point is its world spawn.
  if (!level.world_spawn && level.spawn) {
    level.world_spawn = std::array<std::int32_t, 3>{
        static_cast<std::int32_t>(std::floor((*level.spawn)[0])),
        static_cast<std::int32_t>(std::floor((*level.spawn)[1])),
        static_cast<std::int32_t>(std::floor((*level.spawn)[2]))};
  }
  std::array<std::int32_t, 3> spawn = level.world_spawn.value_or(std::array<std::int32_t, 3>{0, 64, 0});

  List history;
  if (const Tag* h = data.get("version_history"); h && h->type() == Type::List) history = *h->as_list();
  if (history.empty() || history.back() != Tag::int_(kDataVersion)) history.push_back(Tag::int_(kDataVersion));

  List brands;
  if (const Tag* b = data.get("ServerBrands"); b && b->type() == Type::List) brands = *b->as_list();
  bool has_horizon = false;
  for (const Tag& t : brands)
    if (auto s = text(&t); s && *s == "horizon") has_horizon = true;
  if (!has_horizon) brands.push_back(string_tag("horizon"));

  Tag difficulty = compound_or_empty(data.get("difficulty_settings") ? *data.get("difficulty_settings")
                                                                      : Tag{});
  put(difficulty, "difficulty", string_tag(level.difficulty.empty() ? "normal" : level.difficulty));
  put(difficulty, "hardcore", byte_tag(level.hardcore));
  put(difficulty, "locked", byte_tag(level.difficulty_locked));

  std::int64_t now_millis = static_cast<std::int64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());

  put(data, "DataVersion", Tag::int_(kDataVersion));
  {
    Compound version;
    version["Name"] = string_tag(std::string(kVersionName));
    version["Id"] = Tag::int_(kDataVersion);
    version["Snapshot"] = Tag::byte(0);
    version["Series"] = string_tag("main");
    put(data, "Version", Tag::compound(std::move(version)));
  }
  put(data, "version_history", Tag::list(std::move(history)));
  put(data, "version", Tag::int_(19133));
  put(data, "LevelName", string_tag(level.name));
  put(data, "GameType", Tag::int_(level.mode()));
  put(data, "Time", Tag::long_(level.time));
  put(data, "LastPlayed", Tag::long_(now_millis));
  {
    Compound spawn_tag;
    spawn_tag["pos"] = Tag::int_array({spawn[0], spawn[1], spawn[2]});
    spawn_tag["dimension"] = string_tag("minecraft:overworld");
    spawn_tag["yaw"] = Tag::float_(level.world_spawn_angle[0]);
    spawn_tag["pitch"] = Tag::float_(level.world_spawn_angle[1]);
    put(data, "spawn", Tag::compound(std::move(spawn_tag)));
  }
  put(data, "difficulty_settings", difficulty);
  put(data, "initialized", Tag::byte(1));
  put(data, "ServerBrands", Tag::list(std::move(brands)));

  if (uuid) put(data, "singleplayer_uuid", uuid_tag(*uuid));

  if (auto* c = data.as_compound()) {
    if (!c->count("allowCommands")) (*c)["allowCommands"] = Tag::byte(0);
    if (level.allow_commands) (*c)["allowCommands"] = byte_tag(*level.allow_commands);
    if (!c->count("WasModded")) (*c)["WasModded"] = Tag::byte(0);
    bool vanilla_only = level.enabled_features.size() == 1 && level.enabled_features[0] == "minecraft:vanilla";
    if (!level.enabled_features.empty() && !vanilla_only)
      (*c)["enabled_features"] = strings_tag(level.enabled_features);
    if (!c->count("DataPacks")) {
      auto packs = level.data_packs.value_or(std::make_pair(
          std::vector<std::string>{"vanilla"},
          std::vector<std::string>{"minecart_improvements", "redstone_experiments", "trade_rebalance"}));
      Compound dp;
      dp["Enabled"] = strings_tag(packs.first);
      dp["Disabled"] = strings_tag(packs.second);
      (*c)["DataPacks"] = Tag::compound(std::move(dp));
    }
  }

  // Saved data: weather, clocks, (when missing or legacy) worldgen, game rules.
  if (!upload) {
    Compound weather_tag;
    weather_tag["clear_weather_time"] = Tag::int_(level.weather.clear_time);
    weather_tag["rain_time"] = Tag::int_(level.weather.rain_time);
    weather_tag["thunder_time"] = Tag::int_(level.weather.thunder_time);
    weather_tag["raining"] = byte_tag(level.weather.raining);
    weather_tag["thundering"] = byte_tag(level.weather.thundering);
    write_saved_data(dir, "weather", Tag::compound(std::move(weather_tag)));

    Tag clocks = compound_or_empty(read_saved_data(dir, "world_clocks"));
    Tag overworld = compound_or_empty(clocks.get("minecraft:overworld") ? *clocks.get("minecraft:overworld")
                                                                        : Tag{});
    put(overworld, "total_ticks", Tag::long_(level.day_time));
    put(clocks, "minecraft:overworld", overworld);
    Tag end = compound_or_empty(clocks.get("minecraft:the_end") ? *clocks.get("minecraft:the_end") : Tag{});
    put(end, "total_ticks", Tag::long_(level.end_clock.value_or(level.time)));
    put(clocks, "minecraft:the_end", end);
    write_saved_data(dir, "world_clocks", clocks);
  }

  std::error_code exists_ec;
  if (legacy || !std::filesystem::exists(saved_data_path(dir, "world_gen_settings"), exists_ec))
    write_world_gen_settings(dir, level.seed, WorldGen{});

  bool rules_missing = !std::filesystem::exists(saved_data_path(dir, "game_rules"), exists_ec);
  if (rules_missing || !level.game_rules.empty()) {
    Compound rules;
    bool minecarts = std::find(level.enabled_features.begin(), level.enabled_features.end(),
                               std::string(kMinecartImprovements)) != level.enabled_features.end();
    for (const auto& rule : kGameRules) {
      std::string name(rule.name);
      std::int32_t value = rule.default_value;
      if (auto it = level.game_rules.find(name); it != level.game_rules.end()) value = it->second;
      if (is_int_game_rule(name))
        rules["minecraft:" + name] = Tag::int_(value);
      else
        rules["minecraft:" + name] = byte_tag(value != 0);
    }
    if (minecarts) {
      std::int32_t value = kMaxMinecartSpeedDefault;
      if (auto it = level.game_rules.find(std::string(kMaxMinecartSpeedRule)); it != level.game_rules.end()) {
        if (it->second >= kMaxMinecartSpeedMin && it->second <= kMaxMinecartSpeedMax) value = it->second;
      }
      rules["minecraft:" + std::string(kMaxMinecartSpeedRule)] = Tag::int_(value);
    }
    write_saved_data(dir, "game_rules", Tag::compound(std::move(rules)));
  }

  if (write_player) level.write_player(dir);

  Compound root;
  root["Data"] = data;
  write_dat(dir / "level.dat", Tag::compound(std::move(root)));
}

} // namespace

void Level::write(const std::filesystem::path& dir) { write_internal(*this, dir, true, false); }
void Level::write_without_player(const std::filesystem::path& dir) { write_internal(*this, dir, false, false); }
void Level::write_upload(const std::filesystem::path& dir) { write_internal(*this, dir, false, true); }

void Level::write_player(const std::filesystem::path& dir) {
  Uuid uuid = ensure_player_uuid();
  const std::filesystem::path player_file = dir / "players" / "data" / (uuid_text(uuid) + ".dat");
  back_up_unreadable_player(player_file);
  write_dat(player_file, player_tag());
}

} // namespace facile::world::save
