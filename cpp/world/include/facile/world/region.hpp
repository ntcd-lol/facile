#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "facile/core/nbt.hpp"
#include "facile/core/position.hpp"
#include "facile/world/compression.hpp"

namespace facile::world {

// Anvil region files: reading, in-place chunk writes, and export to a new
// region, ported from horizon-world region.rs. Coordinates follow vanilla:
// a region holds 32x32 chunks, its header is two 4 KiB sectors (1024 offsets,
// then 1024 timestamps), and each chunk is a sector-aligned record.
inline constexpr std::size_t kRegionSector = 4096;
inline constexpr std::size_t kRegionHeader = kRegionSector * 2;
inline constexpr std::size_t kRegionMaxCompressed = 64u * 1024u * 1024u;

// One chunk as the file stores it: still compressed, with its timestamp.
struct ChunkRecord {
  Compression compression = Compression::Zlib;
  std::vector<std::uint8_t> compressed;
  std::uint32_t timestamp = 0;

  // Serializes `root` into the file root and compresses it with `compression`.
  [[nodiscard]] static ChunkRecord from_nbt(
      const facile::core::nbt::NamedTag& root, Compression compression, std::uint32_t timestamp,
      const facile::core::nbt::Limits& limits = facile::core::nbt::Limits{});

  // Decompresses and parses the chunk root. Throws on a damaged record.
  [[nodiscard]] facile::core::nbt::NamedTag nbt(
      const facile::core::nbt::Limits& limits = facile::core::nbt::Limits{}) const;
};

// `r.<x>.<z>.mca` -> the region coordinate. Throws for any other name or a
// coordinate that cannot be addressed with signed chunk coordinates.
[[nodiscard]] facile::core::ChunkPos region_position_from_path(const std::filesystem::path& path);

// A region file opened for reading, or for reading and in-place writes.
// Reads a short or empty file as "no chunks" instead of failing, like
// RegionFile's constructor. Move-only: it owns the file handle.
class RegionFile {
 public:
  [[nodiscard]] static RegionFile open(const std::filesystem::path& path);
  [[nodiscard]] static RegionFile open_writable(const std::filesystem::path& path, bool create);

  RegionFile(RegionFile&&) noexcept = default;
  RegionFile& operator=(RegionFile&&) noexcept = default;
  RegionFile(const RegionFile&) = delete;
  RegionFile& operator=(const RegionFile&) = delete;

  [[nodiscard]] facile::core::ChunkPos position() const { return position_; }

  // Writes `record` to the first free run of sectors that holds it. A record
  // needing 256 sectors or more goes to its external `c.X.Z.mcc` file with a
  // one-sector stub. The header is updated before the old sectors are freed.
  void write(facile::core::ChunkPos chunk, const ChunkRecord& record);

  // Removes the chunk. Returns whether the region held it.
  [[nodiscard]] bool clear(facile::core::ChunkPos chunk, std::uint32_t timestamp);

  // Flushes buffered writes to the operating system.
  void sync();

  // Reads a stored chunk, or nullopt when the file cannot deliver it (the
  // same "skip this chunk" behaviour as vanilla's input stream).
  [[nodiscard]] std::optional<ChunkRecord> read(facile::core::ChunkPos chunk);

  // The chunks present, with their timestamps, in slot order.
  [[nodiscard]] std::vector<std::pair<facile::core::ChunkPos, std::uint32_t>> chunks() const;

  // Writes a complete new region, preserving untouched compressed bytes and
  // timestamps. A change replaces or, when nullopt, deletes a chunk. Never
  // overwrites `destination`.
  void export_region(
      const std::filesystem::path& destination,
      const std::vector<std::pair<facile::core::ChunkPos, std::optional<ChunkRecord>>>& changes);

 private:
  RegionFile(std::filesystem::path path, std::fstream file,
             facile::core::ChunkPos position);

  void load_header();
  void write_header();

  // RegionBitmap operations: sectors in use, and the first-free hint.
  void force(std::size_t start, std::size_t count);
  void free(std::size_t start, std::size_t count);
  [[nodiscard]] std::size_t allocate(std::size_t count);

  std::filesystem::path path_;
  facile::core::ChunkPos position_;
  std::fstream file_;
  std::array<std::uint32_t, 1024> offsets_{};
  std::array<std::uint32_t, 1024> timestamps_{};
  std::vector<bool> used_;
  std::size_t first_free_ = 0;
};

// Writes a whole region to a temporary sibling and publishes it with a
// non-overwriting hard link, so a failed export leaves no destination. Move-
// only; the destructor removes the temporary and any unpublished externals.
class RegionWriter {
 public:
  [[nodiscard]] static RegionWriter create(const std::filesystem::path& destination);

  RegionWriter(RegionWriter&&) noexcept;
  RegionWriter& operator=(RegionWriter&&) = delete;
  RegionWriter(const RegionWriter&) = delete;
  RegionWriter& operator=(const RegionWriter&) = delete;
  ~RegionWriter();

  void write(facile::core::ChunkPos chunk, const ChunkRecord& record);
  void finish();

 private:
  RegionWriter() = default;
  void write_record(facile::core::ChunkPos chunk, const ChunkRecord& record);

  std::fstream file_;
  std::filesystem::path temporary_;
  std::filesystem::path destination_;
  facile::core::ChunkPos position_;
  std::array<std::uint32_t, 1024> offsets_{};
  std::array<std::uint32_t, 1024> timestamps_{};
  std::uint32_t next_sector_ = 2;
  std::vector<std::filesystem::path> externals_;
  bool committed_ = false;
  bool failed_ = false;
};

} // namespace facile::world
