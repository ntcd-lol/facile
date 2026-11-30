#include "facile/world/region.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace facile::world {

namespace {

using facile::core::ChunkPos;

constexpr std::uint64_t kMaxSectorAddress = 0x1000000;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

[[nodiscard]] int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return static_cast<int>(getpid());
#endif
}

[[nodiscard]] std::uint32_t read_be32(const std::uint8_t* bytes) {
  return (static_cast<std::uint32_t>(bytes[0]) << 24) |
         (static_cast<std::uint32_t>(bytes[1]) << 16) |
         (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

void write_be32(std::uint8_t* bytes, std::uint32_t value) {
  bytes[0] = static_cast<std::uint8_t>((value >> 24) & 0xFFU);
  bytes[1] = static_cast<std::uint8_t>((value >> 16) & 0xFFU);
  bytes[2] = static_cast<std::uint8_t>((value >> 8) & 0xFFU);
  bytes[3] = static_cast<std::uint8_t>(value & 0xFFU);
}

[[nodiscard]] std::size_t slot(const ChunkPos& region, const ChunkPos& chunk) {
  if (!(chunk.region() == region)) fail("chunk does not belong to this region");
  const auto [x, z] = chunk.region_local();
  return static_cast<std::size_t>(x) + static_cast<std::size_t>(z) * 32;
}

[[nodiscard]] ChunkPos position_at(const ChunkPos& region, std::size_t index) {
  return ChunkPos{region.x * 32 + static_cast<std::int32_t>(index % 32),
                  region.z * 32 + static_cast<std::int32_t>(index / 32)};
}

[[nodiscard]] std::filesystem::path external_path(const std::filesystem::path& directory,
                                                  const ChunkPos& chunk) {
  return directory / ("c." + std::to_string(chunk.x) + "." + std::to_string(chunk.z) + ".mcc");
}

void remove_if_exists(const std::filesystem::path& path) {
  std::error_code error;
  std::filesystem::remove(path, error);
  if (error) fail("failed to remove " + path.string() + ": " + error.message());
}

void flush_stream(std::fstream& file) {
  file.flush();
  if (!file) fail("region file write failed");
}

} // namespace

// ---------------------------------------------------------------------------
// ChunkRecord
// ---------------------------------------------------------------------------

ChunkRecord ChunkRecord::from_nbt(const facile::core::nbt::NamedTag& root, Compression compression,
                                  std::uint32_t timestamp,
                                  const facile::core::nbt::Limits& limits) {
  const auto bytes = facile::core::nbt::write_named(root, limits);
  if (!bytes) fail("failed to serialize chunk NBT");
  ChunkRecord record;
  record.compression = compression;
  record.compressed = compression_encode(compression, *bytes);
  record.timestamp = timestamp;
  return record;
}

facile::core::nbt::NamedTag ChunkRecord::nbt(const facile::core::nbt::Limits& limits) const {
  std::vector<std::uint8_t> decoded;
  compression_decode_into(compression, compressed, limits.max_bytes, decoded);
  const auto root = facile::core::nbt::read_named(std::span<const std::uint8_t>(decoded), limits);
  if (!root) fail("invalid chunk NBT");
  return *root;
}

// ---------------------------------------------------------------------------
// RegionFile
// ---------------------------------------------------------------------------

ChunkPos region_position_from_path(const std::filesystem::path& path) {
  const std::string name = path.filename().string();
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const auto dot = name.find('.', start);
    if (dot == std::string::npos) {
      parts.push_back(name.substr(start));
      break;
    }
    parts.push_back(name.substr(start, dot - start));
    start = dot + 1;
  }
  if (parts.size() != 4 || parts[0] != "r" || parts[3] != "mca") {
    fail("expected r.<x>.<z>.mca");
  }
  const auto parse = [](const std::string& text, const char* what) {
    std::int32_t value = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) fail(what);
    return value;
  };
  const std::int32_t x = parse(parts[1], "invalid region x coordinate");
  const std::int32_t z = parse(parts[2], "invalid region z coordinate");
  if (x < -67'108'864 || x > 67'108'863 || z < -67'108'864 || z > 67'108'863) {
    fail("region coordinate outside chunk coordinate range");
  }
  return ChunkPos{x, z};
}

RegionFile RegionFile::open(const std::filesystem::path& path) {
  const ChunkPos position = region_position_from_path(path);
  std::fstream file(path, std::ios::in | std::ios::binary);
  if (!file) fail("failed to open region file " + path.string());
  return RegionFile(path, std::move(file), position);
}

RegionFile RegionFile::open_writable(const std::filesystem::path& path, bool create) {
  const ChunkPos position = region_position_from_path(path);
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    if (!create) fail("region file does not exist: " + path.string());
    const auto parent = path.parent_path();
    if (!parent.empty()) {
      std::filesystem::create_directories(parent, error);
      if (error) fail("failed to create region directory: " + error.message());
    }
    std::ofstream touch(path, std::ios::binary);
    if (!touch) fail("failed to create region file " + path.string());
  }
  std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
  if (!file) fail("failed to open region file " + path.string());
  return RegionFile(path, std::move(file), position);
}

RegionFile::RegionFile(std::filesystem::path path, std::fstream file, ChunkPos position)
    : path_(std::move(path)), position_(position), file_(std::move(file)) {
  load_header();
}

void RegionFile::load_header() {
  file_.clear();
  file_.seekg(0, std::ios::end);
  const std::streamoff end = file_.tellg();
  const auto file_length = end < 0 ? std::uint64_t{0} : static_cast<std::uint64_t>(end);

  std::array<std::uint8_t, kRegionHeader> header{};
  file_.clear();
  file_.seekg(0, std::ios::beg);
  file_.read(reinterpret_cast<char*>(header.data()),
             static_cast<std::streamsize>(kRegionHeader));
  file_.clear();

  for (std::size_t i = 0; i < offsets_.size(); ++i) {
    offsets_[i] = read_be32(header.data() + i * 4);
    timestamps_[i] = read_be32(header.data() + kRegionSector + i * 4);
    if (offsets_[i] == 0) continue;
    const std::uint64_t start = offsets_[i] >> 8;
    const std::uint64_t count = offsets_[i] & 255U;
    // Vanilla drops entries that overlap the header, are empty, or start past
    // the end of the file.
    if (start < 2 || count == 0 || start * kRegionSector > file_length) {
      offsets_[i] = 0;
    }
  }

  used_.clear();
  first_free_ = 0;
  force(0, 2);
  for (const std::uint32_t offset : offsets_) {
    if (offset != 0) force(offset >> 8, offset & 255U);
  }
  first_free_ = 0;
  while (first_free_ < used_.size() && used_[first_free_]) ++first_free_;
}

void RegionFile::force(std::size_t start, std::size_t count) {
  if (used_.size() < start + count) used_.resize(start + count, false);
  std::fill(used_.begin() + static_cast<std::ptrdiff_t>(start),
            used_.begin() + static_cast<std::ptrdiff_t>(start + count), true);
  if (first_free_ >= start && first_free_ < start + count) {
    std::size_t next = start + count;
    while (next < used_.size() && used_[next]) ++next;
    first_free_ = next;
  }
}

void RegionFile::free(std::size_t start, std::size_t count) {
  const std::size_t end = std::min(start + count, used_.size());
  if (start < end) {
    std::fill(used_.begin() + static_cast<std::ptrdiff_t>(start),
              used_.begin() + static_cast<std::ptrdiff_t>(end), false);
    first_free_ = std::min(first_free_, start);
  }
}

std::size_t RegionFile::allocate(std::size_t count) {
  std::size_t current = first_free_;
  for (;;) {
    std::size_t start = current;
    while (start < used_.size() && used_[start]) ++start;
    std::size_t end = start;
    while (end < used_.size() && !used_[end]) ++end;
    if (end == used_.size() || end - start >= count) {
      force(start, count);
      return start;
    }
    current = end;
  }
}

void RegionFile::write_header() {
  std::array<std::uint8_t, kRegionHeader> header{};
  for (std::size_t i = 0; i < offsets_.size(); ++i) {
    write_be32(header.data() + i * 4, offsets_[i]);
    write_be32(header.data() + kRegionSector + i * 4, timestamps_[i]);
  }
  file_.clear();
  file_.seekp(0, std::ios::beg);
  file_.write(reinterpret_cast<const char*>(header.data()),
              static_cast<std::streamsize>(kRegionHeader));
  flush_stream(file_);
}

void RegionFile::write(facile::core::ChunkPos chunk, const ChunkRecord& record) {
  const std::size_t i = slot(position_, chunk);
  if (record.compressed.size() > kRegionMaxCompressed) {
    fail("compressed chunk limit exceeded");
  }
  const std::size_t required = (record.compressed.size() + 5 + kRegionSector - 1) / kRegionSector;
  const bool external = required >= 256;
  const std::size_t sectors = external ? 1 : required;
  const std::size_t start = allocate(sectors);
  if (static_cast<std::uint64_t>(start) + sectors > kMaxSectorAddress) {
    free(start, sectors);
    fail("region sector address limit exceeded");
  }

  auto directory = path_.parent_path();
  if (directory.empty()) directory = ".";
  const auto external_file = external_path(directory, chunk);

  std::vector<std::uint8_t> data;
  data.reserve(sectors * kRegionSector);
  if (external) {
    const auto temporary = directory / (".c." + std::to_string(chunk.x) + "." +
                                        std::to_string(chunk.z) + ".mcc.tmp");
    try {
      {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) fail("failed to create external chunk " + temporary.string());
        file.write(reinterpret_cast<const char*>(record.compressed.data()),
                   static_cast<std::streamsize>(record.compressed.size()));
        file.flush();
        if (!file) fail("failed to write external chunk " + temporary.string());
      }
      std::error_code error;
      std::filesystem::rename(temporary, external_file, error);
      if (error) fail("failed to publish external chunk: " + error.message());
    } catch (...) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      free(start, sectors);
      throw;
    }
    data.resize(4);
    write_be32(data.data(), 1);
    data.push_back(static_cast<std::uint8_t>(record.compression) | 128U);
  } else {
    data.resize(4);
    write_be32(data.data(), static_cast<std::uint32_t>(record.compressed.size() + 1));
    data.push_back(static_cast<std::uint8_t>(record.compression));
    data.insert(data.end(), record.compressed.begin(), record.compressed.end());
  }
  data.resize(sectors * kRegionSector, 0);

  file_.clear();
  file_.seekp(static_cast<std::streamoff>(static_cast<std::uint64_t>(start) * kRegionSector));
  file_.write(reinterpret_cast<const char*>(data.data()),
              static_cast<std::streamsize>(data.size()));
  file_.flush();
  if (!file_) {
    free(start, sectors);
    fail("failed to write chunk record");
  }

  const std::uint32_t old = offsets_[i];
  offsets_[i] = (static_cast<std::uint32_t>(start) << 8) | static_cast<std::uint32_t>(sectors);
  timestamps_[i] = record.timestamp;
  write_header();
  if (!external) remove_if_exists(external_file);
  if (old != 0) free(old >> 8, old & 255U);
}

bool RegionFile::clear(facile::core::ChunkPos chunk, std::uint32_t timestamp) {
  const std::size_t i = slot(position_, chunk);
  const std::uint32_t old = offsets_[i];
  if (old == 0) return false;
  offsets_[i] = 0;
  timestamps_[i] = timestamp;
  write_header();
  auto directory = path_.parent_path();
  if (directory.empty()) directory = ".";
  remove_if_exists(external_path(directory, chunk));
  free(old >> 8, old & 255U);
  return true;
}

void RegionFile::sync() {
  file_.flush();
  if (!file_) fail("region file flush failed");
}

std::optional<ChunkRecord> RegionFile::read(facile::core::ChunkPos chunk) {
  const std::size_t i = slot(position_, chunk);
  const std::uint32_t offset = offsets_[i];
  if (offset == 0) return std::nullopt;

  file_.clear();
  file_.seekg(static_cast<std::streamoff>(static_cast<std::uint64_t>(offset >> 8) * kRegionSector));
  std::array<std::uint8_t, 5> header{};
  file_.read(reinterpret_cast<char*>(header.data()), 5);
  if (file_.gcount() < 5) {
    file_.clear();
    return std::nullopt; // "Chunk header is truncated"
  }
  const std::uint32_t length = read_be32(header.data());
  if (length == 0) return std::nullopt; // "Chunk is allocated, but stream is missing"
  if (static_cast<std::uint64_t>(length) + 4 > (static_cast<std::uint64_t>(offset & 255U) *
                                                static_cast<std::uint64_t>(kRegionSector))) {
    return std::nullopt; // "Chunk stream is truncated"
  }
  const auto compression = compression_try_from_u8(header[4] & 127U);
  if (!compression) fail("unsupported region compression ID");

  std::vector<std::uint8_t> compressed;
  if ((header[4] & 128U) != 0U) {
    auto directory = path_.parent_path();
    if (directory.empty()) directory = ".";
    const auto path = external_path(directory, chunk);
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return std::nullopt;
    const auto size = std::filesystem::file_size(path, error);
    if (error) return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    if (!file) fail("failed to open external chunk " + path.string());
    compressed.resize(std::min<std::uintmax_t>(size, kRegionMaxCompressed + 1));
    file.read(reinterpret_cast<char*>(compressed.data()),
              static_cast<std::streamsize>(compressed.size()));
    compressed.resize(static_cast<std::size_t>(file.gcount()));
    if (compressed.size() > kRegionMaxCompressed) {
      fail("external chunk compressed limit exceeded");
    }
  } else {
    compressed.resize(length - 1);
    file_.read(reinterpret_cast<char*>(compressed.data()),
               static_cast<std::streamsize>(compressed.size()));
    if (file_.gcount() != static_cast<std::streamsize>(compressed.size())) {
      file_.clear();
      return std::nullopt;
    }
  }
  return ChunkRecord{*compression, std::move(compressed), timestamps_[i]};
}

std::vector<std::pair<facile::core::ChunkPos, std::uint32_t>> RegionFile::chunks() const {
  std::vector<std::pair<facile::core::ChunkPos, std::uint32_t>> result;
  for (std::size_t i = 0; i < offsets_.size(); ++i) {
    if (offsets_[i] != 0) result.emplace_back(position_at(position_, i), timestamps_[i]);
  }
  return result;
}

void RegionFile::export_region(
    const std::filesystem::path& destination,
    const std::vector<std::pair<facile::core::ChunkPos, std::optional<ChunkRecord>>>& changes) {
  if (!(region_position_from_path(destination) == position_)) {
    fail("export region coordinates differ");
  }
  std::map<std::size_t, const std::optional<ChunkRecord>*> replacements;
  for (const auto& [chunk, record] : changes) {
    const std::size_t i = slot(position_, chunk);
    if (!replacements.emplace(i, &record).second) fail("duplicate chunk override");
  }

  RegionWriter writer = RegionWriter::create(destination);
  for (std::size_t i = 0; i < offsets_.size(); ++i) {
    const ChunkPos chunk = position_at(position_, i);
    const auto replacement = replacements.find(i);
    if (replacement != replacements.end()) {
      if (replacement->second->has_value()) {
        writer.write(chunk, **replacement->second);
      }
    } else if (auto record = read(chunk)) {
      writer.write(chunk, *record);
    }
  }
  writer.finish();
}

// ---------------------------------------------------------------------------
// RegionWriter
// ---------------------------------------------------------------------------

RegionWriter RegionWriter::create(const std::filesystem::path& destination) {
  const ChunkPos position = region_position_from_path(destination);
  std::error_code error;
  if (std::filesystem::exists(destination, error)) {
    fail("destination region already exists");
  }
  auto parent = destination.parent_path();
  if (parent.empty()) parent = ".";
  std::filesystem::create_directories(parent, error);
  if (error) fail("failed to create region directory: " + error.message());

  static std::atomic<std::uint32_t> next_temp{0};

  RegionWriter writer;
  writer.position_ = position;
  writer.destination_ = destination;
  for (;;) {
    const auto temporary =
        parent / (".horizon-" + std::to_string(process_id()) + "-" +
                  std::to_string(next_temp.fetch_add(1, std::memory_order_relaxed)) + ".tmp");
    if (std::filesystem::exists(temporary, error)) continue;
    {
      std::ofstream probe(temporary, std::ios::binary | std::ios::trunc);
      if (!probe) fail("failed to create region temporary " + temporary.string());
    }
    writer.file_.open(temporary, std::ios::in | std::ios::out | std::ios::binary);
    if (!writer.file_) fail("failed to open region temporary " + temporary.string());
    writer.temporary_ = temporary;
    break;
  }

  std::array<char, kRegionHeader> zeros{};
  writer.file_.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
  if (!writer.file_) fail("failed to initialize region temporary");
  return writer;
}

RegionWriter::RegionWriter(RegionWriter&& other) noexcept
    : file_(std::move(other.file_)),
      temporary_(std::move(other.temporary_)),
      destination_(std::move(other.destination_)),
      position_(other.position_),
      offsets_(other.offsets_),
      timestamps_(other.timestamps_),
      next_sector_(other.next_sector_),
      externals_(std::move(other.externals_)),
      committed_(other.committed_),
      failed_(other.failed_) {
  other.temporary_.clear();
  other.externals_.clear();
  other.committed_ = false;
}

RegionWriter::~RegionWriter() {
  if (file_.is_open()) file_.close();
  if (!temporary_.empty()) {
    std::error_code ignored;
    std::filesystem::remove(temporary_, ignored);
  }
  if (!committed_) {
    for (const auto& path : externals_) {
      std::error_code ignored;
      std::filesystem::remove(path, ignored);
    }
  }
}

void RegionWriter::write(facile::core::ChunkPos chunk, const ChunkRecord& record) {
  if (failed_) fail("region writer failed previously");
  try {
    write_record(chunk, record);
  } catch (...) {
    failed_ = true;
    throw;
  }
}

void RegionWriter::write_record(facile::core::ChunkPos chunk, const ChunkRecord& record) {
  const std::size_t i = slot(position_, chunk);
  if (offsets_[i] != 0) fail("chunk already written");
  if (record.compressed.size() > kRegionMaxCompressed) {
    fail("compressed chunk limit exceeded");
  }
  const std::size_t required = (record.compressed.size() + 5 + kRegionSector - 1) / kRegionSector;
  const bool external = required >= 256;
  const std::uint32_t sectors = external ? 1U : static_cast<std::uint32_t>(required);
  if (static_cast<std::uint64_t>(next_sector_) + sectors > kMaxSectorAddress) {
    fail("region sector address limit exceeded");
  }
  const std::uint32_t start = next_sector_;

  if (external) {
    auto directory = destination_.parent_path();
    if (directory.empty()) directory = ".";
    const auto path = external_path(directory, chunk);
    std::error_code error;
    if (std::filesystem::exists(path, error)) fail("external chunk already exists");
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) fail("failed to create external chunk " + path.string());
    file.write(reinterpret_cast<const char*>(record.compressed.data()),
               static_cast<std::streamsize>(record.compressed.size()));
    file.flush();
    if (!file) fail("failed to write external chunk " + path.string());
    file.close();
    externals_.push_back(path);
  }

  file_.clear();
  file_.seekp(static_cast<std::streamoff>(static_cast<std::uint64_t>(start) * kRegionSector));
  std::array<std::uint8_t, 5> header{};
  write_be32(header.data(), external ? 1U : static_cast<std::uint32_t>(record.compressed.size() + 1));
  header[4] = static_cast<std::uint8_t>(record.compression) | (external ? 128U : 0U);
  file_.write(reinterpret_cast<const char*>(header.data()), 5);
  if (!external) {
    file_.write(reinterpret_cast<const char*>(record.compressed.data()),
                static_cast<std::streamsize>(record.compressed.size()));
  }
  if (!file_) fail("failed to write region record");

  offsets_[i] = (start << 8) | sectors;
  timestamps_[i] = record.timestamp;
  next_sector_ += sectors;
}

void RegionWriter::finish() {
  if (failed_) fail("cannot publish a failed region writer");

  const std::uint64_t target = static_cast<std::uint64_t>(next_sector_) * kRegionSector;
  file_.flush();
  file_.clear();
  file_.seekp(0, std::ios::end);
  const std::streamoff end = file_.tellp();
  const auto current = end < 0 ? std::uint64_t{0} : static_cast<std::uint64_t>(end);
  if (current < target) {
    file_.clear();
    file_.seekp(static_cast<std::streamoff>(target - 1));
    file_.put(0);
    file_.flush();
    if (!file_) fail("failed to extend region file");
  }

  file_.clear();
  file_.seekp(0, std::ios::beg);
  std::array<std::uint8_t, kRegionSector> header{};
  for (std::size_t i = 0; i < offsets_.size(); ++i) {
    write_be32(header.data() + i * 4, offsets_[i]);
  }
  file_.write(reinterpret_cast<const char*>(header.data()),
              static_cast<std::streamsize>(header.size()));
  for (std::size_t i = 0; i < timestamps_.size(); ++i) {
    write_be32(header.data() + i * 4, timestamps_[i]);
  }
  file_.write(reinterpret_cast<const char*>(header.data()),
              static_cast<std::streamsize>(header.size()));
  flush_stream(file_);

  std::error_code error;
  std::filesystem::create_hard_link(temporary_, destination_, error);
  if (error) fail("failed to publish region: " + error.message());
  committed_ = true;
}

} // namespace facile::world
