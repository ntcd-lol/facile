#include "facile/world/region.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

using facile::core::ChunkPos;
using facile::core::nbt::Compound;
using facile::core::nbt::List;
using facile::core::nbt::NamedTag;
using facile::core::nbt::Tag;
using facile::world::ChunkRecord;
using facile::world::Compression;
using facile::world::RegionFile;
using facile::world::RegionWriter;

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

template <class Fn>
bool throws(Fn&& fn) {
  try {
    fn();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return static_cast<int>(getpid());
#endif
}

std::filesystem::path test_root() {
  return std::filesystem::temp_directory_path() /
         ("facile-region-" + std::to_string(process_id()));
}

NamedTag chunk_root(int x, int z) {
  Compound fields;
  fields.emplace("xPos", Tag::int_(x));
  fields.emplace("zPos", Tag::int_(z));
  fields.emplace("Status", Tag::string("full"));
  fields.emplace("LastUpdate", Tag::long_(123456789));
  Compound heightmaps;
  heightmaps.emplace("MOTION_BLOCKING", Tag::long_array({1, 2, 3}));
  fields.emplace("heightmaps", Tag::compound(std::move(heightmaps)));
  List sections;
  sections.push_back(Tag::byte(1));
  sections.push_back(Tag::byte(2));
  fields.emplace("sections", Tag::list(std::move(sections)));
  return NamedTag{"", Tag::compound(std::move(fields))};
}

ChunkRecord record(int x, int z, Compression compression, std::uint32_t timestamp) {
  return ChunkRecord::from_nbt(chunk_root(x, z), compression, timestamp);
}

bool same_record(const ChunkRecord& a, const ChunkRecord& b) {
  return a.compression == b.compression && a.compressed == b.compressed &&
         a.timestamp == b.timestamp;
}

std::uint32_t read_be32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
  return (static_cast<std::uint32_t>(bytes[offset]) << 24) |
         (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) |
         (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) |
         static_cast<std::uint32_t>(bytes[offset + 3]);
}

void write_be32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
  bytes[offset] = static_cast<std::uint8_t>((value >> 24) & 0xFFU);
  bytes[offset + 1] = static_cast<std::uint8_t>((value >> 16) & 0xFFU);
  bytes[offset + 2] = static_cast<std::uint8_t>((value >> 8) & 0xFFU);
  bytes[offset + 3] = static_cast<std::uint8_t>(value & 0xFFU);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<std::uint8_t> bytes;
  file.seekg(0, std::ios::end);
  const auto size = file.tellg();
  if (size > 0) {
    bytes.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
  }
  return bytes;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
}

void test_position_from_path() {
  check(facile::world::region_position_from_path("r.0.0.mca") == ChunkPos(0, 0),
        "r.0.0.mca is region 0,0");
  check(facile::world::region_position_from_path("r.-3.7.mca") == ChunkPos(-3, 7),
        "negative region coordinates parse");
  check(facile::world::region_position_from_path("some/dir/r.12.-4.mca") == ChunkPos(12, -4),
        "a path with directories parses");
  check(facile::world::region_position_from_path("r.-67108864.67108863.mca") ==
            ChunkPos(-67108864, 67108863),
        "the chunk coordinate limits are accepted");

  const char* invalid[] = {"r.0.mca",       "x.0.0.mca",        "r.a.0.mca",
                           "r.0.0.old",     "r.0.0.mca.tmp",    "r.67108864.0.mca",
                           "r.-67108865.0.mca", "r.0.0.mca "};
  for (const char* name : invalid) {
    check(throws([&] { (void)facile::world::region_position_from_path(name); }),
          std::string("invalid region name is rejected: ") + name);
  }
}

void test_chunk_record_nbt() {
  const auto root = chunk_root(3, -2);
  for (const Compression compression : {Compression::None, Compression::Zlib, Compression::Gzip}) {
    const ChunkRecord stored = ChunkRecord::from_nbt(root, compression, 77);
    check(stored.compression == compression, "record keeps its codec");
    check(stored.timestamp == 77, "record keeps its timestamp");
    const NamedTag decoded = stored.nbt();
    check(decoded.name == root.name, "chunk root name survives");
    check(decoded.tag == root.tag, "chunk root payload survives");

    ChunkRecord damaged = stored;
    damaged.compressed[0] ^= 0xFF;
    check(throws([&] { (void)damaged.nbt(); }), "damaged compressed chunk is rejected");
  }

  const ChunkRecord record = ChunkRecord::from_nbt(root, Compression::Zlib, 1);
  check(throws([&] {
          ChunkRecord copy = record;
          copy.compression = Compression::Lz4;
          (void)copy.nbt();
        }),
        "unimplemented LZ4 chunk codec is reported");
}

void test_region_round_trip() {
  const auto directory = test_root() / "round-trip";
  const auto path = directory / "r.0.0.mca";

  const ChunkRecord first = record(0, 0, Compression::Zlib, 100);
  const ChunkRecord corner = record(31, 31, Compression::None, 101);
  const ChunkRecord middle = record(5, 7, Compression::Gzip, 102);

  {
    RegionFile region = RegionFile::open_writable(path, true);
    check(region.position() == ChunkPos(0, 0), "opened region has the file's position");
    check(region.chunks().empty(), "a new region has no chunks");
    check(!region.read(ChunkPos(0, 0)).has_value(), "a missing chunk reads as none");

    region.write(ChunkPos(0, 0), first);
    region.write(ChunkPos(31, 31), corner);
    region.write(ChunkPos(5, 7), middle);
    region.sync();

    const auto stored = region.chunks();
    check(stored.size() == 3, "three chunks are stored");
    check(region.read(ChunkPos(0, 0)).has_value() &&
              same_record(*region.read(ChunkPos(0, 0)), first),
          "zlib chunk reads back byte-exactly");
    check(region.read(ChunkPos(31, 31)).has_value() &&
              same_record(*region.read(ChunkPos(31, 31)), corner),
          "uncompressed chunk reads back byte-exactly");
    check(region.read(ChunkPos(5, 7)).has_value() &&
              same_record(*region.read(ChunkPos(5, 7)), middle),
          "gzip chunk reads back byte-exactly");

    check(throws([&] { region.write(ChunkPos(32, 0), first); }),
          "a chunk from another region is rejected");

    check(region.clear(ChunkPos(31, 31), 555), "clearing a stored chunk reports true");
    check(!region.clear(ChunkPos(31, 31), 556), "clearing an absent chunk reports false");
    check(!region.read(ChunkPos(31, 31)).has_value(), "a cleared chunk is gone");
    region.write(ChunkPos(31, 31), corner);
  }

  const auto header = read_file(path);
  check(header.size() >= facile::world::kRegionHeader, "the region keeps a full header");
  const std::size_t first_slot = 0;
  check(read_be32(header, first_slot * 4) != 0, "the header points at the first chunk");
  check(read_be32(header, (2 * 32 + 3) * 4) == 0, "an unused slot stays zero");
  check(read_be32(header, facile::world::kRegionSector + first_slot * 4) == 100,
        "the header timestamp matches");

  {
    RegionFile region = RegionFile::open(path);
    check(region.chunks().size() == 3, "reopened region keeps its chunks");
    check(region.read(ChunkPos(5, 7)).has_value() &&
              same_record(*region.read(ChunkPos(5, 7)), middle),
          "reopened region reads the same record");
    check(!region.read(ChunkPos(1, 1)).has_value(), "reopened region has no absent chunk");
  }
}

void test_external_chunk() {
  const auto directory = test_root() / "external";
  const auto path = directory / "r.1.2.mca";
  const auto external = directory / "c.40.70.mcc";

  std::vector<std::uint8_t> payload(1'100'000);
  for (std::size_t i = 0; i < payload.size(); ++i) {
    payload[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
  }
  const ChunkRecord large{Compression::None, payload, 9};

  {
    RegionFile region = RegionFile::open_writable(path, true);
    region.write(ChunkPos(40, 70), large);
    check(std::filesystem::exists(external), "an oversized chunk gets an .mcc file");
    const auto back = region.read(ChunkPos(40, 70));
    check(back.has_value() && same_record(*back, large),
          "an external chunk reads back byte-exactly");

    const auto header = read_file(path);
    const std::size_t slot = 8 + 6 * 32;
    const std::uint32_t offset = read_be32(header, slot * 4);
    check(offset != 0 && (offset & 255U) == 1, "the external chunk uses a one-sector stub");
    const std::size_t stub = static_cast<std::size_t>(offset >> 8) * 4096;
    check(read_be32(header, stub) == 1, "the stub length is one byte");
    check((header[stub + 4] & 128U) != 0, "the stub marks the external flag");

    check(region.clear(ChunkPos(40, 70), 10), "an external chunk can be cleared");
    check(!std::filesystem::exists(external), "clearing removes the .mcc file");
  }
}

void test_export() {
  const auto directory = test_root() / "export";
  const auto source = directory / "r.0.0.mca";
  const auto destination = directory / "copy" / "r.0.0.mca";

  const ChunkRecord first = record(0, 0, Compression::Zlib, 1);
  const ChunkRecord second_old = record(1, 0, Compression::None, 2);
  const ChunkRecord third = record(2, 0, Compression::Gzip, 3);
  const ChunkRecord second_new = record(1, 0, Compression::Zlib, 20);

  RegionFile region = RegionFile::open_writable(source, true);
  region.write(ChunkPos(0, 0), first);
  region.write(ChunkPos(1, 0), second_old);
  region.write(ChunkPos(2, 0), third);

  region.export_region(destination,
                       {{ChunkPos(1, 0), second_new}, {ChunkPos(2, 0), std::nullopt}});
  {
    RegionFile copy = RegionFile::open(destination);
    const auto chunks = copy.chunks();
    check(chunks.size() == 2, "export keeps untouched chunks and drops deleted ones");
    check(copy.read(ChunkPos(0, 0)).has_value() &&
              same_record(*copy.read(ChunkPos(0, 0)), first),
          "export preserves untouched compressed bytes");
    check(copy.read(ChunkPos(1, 0)).has_value() &&
              same_record(*copy.read(ChunkPos(1, 0)), second_new),
          "export applies a replacement");
    check(!copy.read(ChunkPos(2, 0)).has_value(), "export applies a deletion");
  }

  check(throws([&] { region.export_region(destination, {}); }),
        "export refuses to overwrite a destination");
  check(throws([&] {
          region.export_region(directory / "copy2" / "r.0.0.mca",
                               {{ChunkPos(0, 0), first}, {ChunkPos(0, 0), second_old}});
        }),
        "duplicate overrides are rejected");
  check(throws([&] { region.export_region(directory / "copy3" / "r.1.0.mca", {}); }),
        "export requires matching region coordinates");
}

void test_region_writer() {
  const auto directory = test_root() / "writer";
  const auto destination = directory / "r.0.0.mca";
  const ChunkRecord stored = record(4, 5, Compression::Zlib, 44);

  {
    RegionWriter writer = RegionWriter::create(destination);
    writer.write(ChunkPos(4, 5), stored);
    check(throws([&] { writer.write(ChunkPos(4, 5), stored); }),
          "a chunk cannot be written twice");
    check(throws([&] { writer.finish(); }),
          "a failed writer cannot publish");
  }
  check(!std::filesystem::exists(destination), "a failed writer leaves no destination");

  {
    RegionWriter writer = RegionWriter::create(destination);
    writer.write(ChunkPos(4, 5), stored);
    writer.finish();
  }
  {
    RegionFile region = RegionFile::open(destination);
    check(region.chunks().size() == 1, "a finished writer publishes one chunk");
    check(region.read(ChunkPos(4, 5)).has_value() &&
              same_record(*region.read(ChunkPos(4, 5)), stored),
          "a finished writer's record reads back");
  }
  check(throws([&] { (void)RegionWriter::create(destination); }),
        "a writer refuses an existing destination");
}

void test_corrupt_region() {
  const auto directory = test_root() / "corrupt";
  std::filesystem::create_directories(directory);
  const std::vector<std::uint8_t> empty_header(facile::world::kRegionHeader, 0);

  // Slot 0 overlaps the header, slot 1 is past the end of the file, slot 2
  // claims no sectors: all three are dropped on open.
  {
    auto header = empty_header;
    write_be32(header, 0 * 4, (1U << 8) | 1U);
    write_be32(header, 1 * 4, (100U << 8) | 1U);
    write_be32(header, 2 * 4, (2U << 8) | 0U);
    const auto path = directory / "r.0.0.mca";
    write_file(path, header);
    RegionFile region = RegionFile::open(path);
    check(region.chunks().empty(), "invalid header entries are dropped");
  }

  // A valid offset with no chunk data behind it reads as absent.
  {
    auto header = empty_header;
    write_be32(header, 0 * 4, (2U << 8) | 1U);
    const auto path = directory / "r.1.0.mca";
    write_file(path, header);
    RegionFile region = RegionFile::open(path);
    check(region.chunks().size() == 1, "a plausible header entry is kept");
    check(!region.read(ChunkPos(32, 0)).has_value(), "a truncated chunk reads as absent");
  }

  // A chunk whose stream length exceeds its sectors reads as absent.
  {
    auto bytes = empty_header;
    bytes.resize(facile::world::kRegionHeader + facile::world::kRegionSector, 0);
    write_be32(bytes, 0 * 4, (2U << 8) | 1U);
    write_be32(bytes, facile::world::kRegionHeader, 5000);
    bytes[facile::world::kRegionHeader + 4] = static_cast<std::uint8_t>(Compression::None);
    const auto path = directory / "r.2.0.mca";
    write_file(path, bytes);
    RegionFile region = RegionFile::open(path);
    check(!region.read(ChunkPos(64, 0)).has_value(), "an oversized stream reads as absent");
  }

  // An unknown compression id is a damaged chunk, not an absent one.
  {
    auto bytes = empty_header;
    bytes.resize(facile::world::kRegionHeader + facile::world::kRegionSector, 0);
    write_be32(bytes, 0 * 4, (2U << 8) | 1U);
    write_be32(bytes, facile::world::kRegionHeader, 2);
    bytes[facile::world::kRegionHeader + 4] = 7;
    const auto path = directory / "r.3.0.mca";
    write_file(path, bytes);
    RegionFile region = RegionFile::open(path);
    check(throws([&] { (void)region.read(ChunkPos(96, 0)); }),
          "an unknown compression id is an error");
  }

  // An external stub whose .mcc file is gone reads as absent.
  {
    auto bytes = empty_header;
    bytes.resize(facile::world::kRegionHeader + facile::world::kRegionSector, 0);
    write_be32(bytes, 0 * 4, (2U << 8) | 1U);
    write_be32(bytes, facile::world::kRegionHeader, 1);
    bytes[facile::world::kRegionHeader + 4] =
        static_cast<std::uint8_t>(Compression::None) | 128U;
    const auto path = directory / "r.4.0.mca";
    write_file(path, bytes);
    RegionFile region = RegionFile::open(path);
    check(!region.read(ChunkPos(128, 0)).has_value(), "a missing .mcc reads as absent");
  }
}

} // namespace

int main() {
  const auto root = test_root();
  std::error_code ignored;
  std::filesystem::remove_all(root, ignored);

  test_position_from_path();
  test_chunk_record_nbt();
  test_region_round_trip();
  test_external_chunk();
  test_export();
  test_region_writer();
  test_corrupt_region();

  std::filesystem::remove_all(root, ignored);

  if (failures != 0) {
    std::cerr << failures << " checks failed\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}
