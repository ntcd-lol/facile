#include "facile/world/compression.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace facile::world {

namespace {

[[nodiscard]] std::runtime_error invalid(const char* message) {
  return std::runtime_error(message);
}

// ---------------------------------------------------------------------------
// Checksums
// ---------------------------------------------------------------------------

constexpr std::array<std::uint32_t, 256> make_crc32_table() {
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t n = 0; n < 256; ++n) {
    std::uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = (c & 1U) != 0U ? 0xEDB88320U ^ (c >> 1) : (c >> 1);
    table[n] = c;
  }
  return table;
}

inline constexpr std::array<std::uint32_t, 256> kCrc32Table = make_crc32_table();

[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = 0xFFFFFFFFU;
  for (const std::uint8_t byte : bytes) {
    crc = kCrc32Table[(crc ^ byte) & 0xFFU] ^ (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFU;
}

[[nodiscard]] std::uint32_t adler32(std::span<const std::uint8_t> bytes) {
  constexpr std::uint32_t kMod = 65521U;
  std::uint32_t a = 1;
  std::uint32_t b = 0;
  for (const std::uint8_t byte : bytes) {
    a += byte;
    if (a >= kMod) a -= kMod;
    b += a;
    if (b >= kMod) b -= kMod;
  }
  return (b << 16) | a;
}

// ---------------------------------------------------------------------------
// DEFLATE (RFC 1951)
// ---------------------------------------------------------------------------

constexpr int kMaxBits = 15;

class BitReader {
 public:
  explicit BitReader(std::span<const std::uint8_t> data) : data_(data) {}

  [[nodiscard]] int bit() {
    if (bits_ == 0) {
      if (pos_ >= data_.size()) {
        ok_ = false;
        return 0;
      }
      buffer_ = data_[pos_++];
      bits_ = 8;
    }
    const int value = static_cast<int>(buffer_ & 1U);
    buffer_ >>= 1;
    --bits_;
    return value;
  }

  [[nodiscard]] std::uint32_t bits(int count) {
    std::uint32_t value = 0;
    for (int i = 0; i < count; ++i) value |= static_cast<std::uint32_t>(bit()) << i;
    return value;
  }

  // Drops the unused bits of the current byte so the next read starts on a
  // byte boundary (stored blocks and the zlib/gzip trailers need this).
  void align() {
    bits_ = 0;
    buffer_ = 0;
  }

  [[nodiscard]] std::size_t pos() const { return pos_; }
  [[nodiscard]] std::span<const std::uint8_t> data() const { return data_; }
  [[nodiscard]] bool ok() const { return ok_; }

  void advance(std::size_t count) { pos_ += count; }

 private:
  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
  std::uint32_t buffer_ = 0;
  int bits_ = 0;
  bool ok_ = true;
};

struct Huffman {
  std::array<int, kMaxBits + 1> count{};
  std::vector<int> symbol;
};

// Canonical Huffman construction and decoding, the table-free form from
// zlib's puff: counts per length, symbols ordered by code, one bit at a time.
[[nodiscard]] bool build_huffman(Huffman& huffman, const std::uint8_t* lengths, int count) {
  huffman.count.fill(0);
  for (int i = 0; i < count; ++i) {
    if (lengths[i] > kMaxBits) return false;
    ++huffman.count[lengths[i]];
  }
  if (huffman.count[0] == count) {
    huffman.symbol.clear();
    return true;
  }
  int left = 1;
  for (int length = 1; length <= kMaxBits; ++length) {
    left <<= 1;
    left -= huffman.count[length];
    if (left < 0) return false; // over-subscribed
  }
  std::array<int, kMaxBits + 1> offsets{};
  offsets[1] = 0;
  for (int length = 1; length < kMaxBits; ++length) {
    offsets[length + 1] = offsets[length] + huffman.count[length];
  }
  huffman.symbol.assign(static_cast<std::size_t>(count), 0);
  for (int i = 0; i < count; ++i) {
    if (lengths[i] != 0) {
      huffman.symbol[static_cast<std::size_t>(offsets[lengths[i]]++)] = i;
    }
  }
  return true;
}

[[nodiscard]] int huffman_decode(BitReader& reader, const Huffman& huffman) {
  int code = 0;
  int first = 0;
  int index = 0;
  for (int length = 1; length <= kMaxBits; ++length) {
    code |= reader.bit();
    const int count = huffman.count[length];
    if (code - first < count) return huffman.symbol[static_cast<std::size_t>(index + (code - first))];
    index += count;
    first = (first + count) << 1;
    code <<= 1;
  }
  return -1;
}

void build_fixed_huffman(Huffman& literal, Huffman& distance) {
  std::array<std::uint8_t, 288> lengths{};
  for (int i = 0; i <= 143; ++i) lengths[static_cast<std::size_t>(i)] = 8;
  for (int i = 144; i <= 255; ++i) lengths[static_cast<std::size_t>(i)] = 9;
  for (int i = 256; i <= 279; ++i) lengths[static_cast<std::size_t>(i)] = 7;
  for (int i = 280; i <= 287; ++i) lengths[static_cast<std::size_t>(i)] = 8;
  (void)build_huffman(literal, lengths.data(), 288);

  std::array<std::uint8_t, 32> distance_lengths{};
  distance_lengths.fill(5);
  (void)build_huffman(distance, distance_lengths.data(), 32);
}

constexpr std::array<int, 29> kLengthBase = {
    3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<int, 29> kLengthExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                              2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<int, 30> kDistanceBase = {
    1,    2,    3,    4,    5,    7,     9,     13,    17,    25,
    33,   49,   65,   97,   129,  193,   257,   385,   513,   769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<int, 30> kDistanceExtra = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// Inflates one raw DEFLATE stream starting at the current bit position and
// returns the byte offset just past its final block. Output is appended to
// `output`; `max_output` caps the total size.
[[nodiscard]] std::size_t inflate_raw(std::span<const std::uint8_t> data, std::size_t max_output,
                                      std::vector<std::uint8_t>& output) {
  BitReader reader(data);

  const auto emit = [&](std::uint8_t byte) {
    if (output.size() >= max_output) throw invalid("decompression limit exceeded");
    output.push_back(byte);
  };

  Huffman fixed_literal;
  Huffman fixed_distance;
  build_fixed_huffman(fixed_literal, fixed_distance);

  for (;;) {
    const bool final_block = reader.bit() != 0;
    const int type = static_cast<int>(reader.bits(2));
    if (!reader.ok()) throw invalid("truncated deflate stream");

    if (type == 0) {
      reader.align();
      const std::size_t start = reader.pos();
      if (start + 4 > data.size()) throw invalid("truncated deflate stored block");
      const std::uint16_t length =
          static_cast<std::uint16_t>(data[start] | (data[start + 1] << 8));
      const std::uint16_t complement =
          static_cast<std::uint16_t>(data[start + 2] | (data[start + 3] << 8));
      if (static_cast<std::uint16_t>(length ^ 0xFFFFU) != complement) {
        throw invalid("invalid deflate stored block length");
      }
      if (static_cast<std::size_t>(length) > data.size() - (start + 4)) {
        throw invalid("truncated deflate stored block");
      }
      const std::size_t room = max_output > output.size() ? max_output - output.size() : 0;
      if (static_cast<std::size_t>(length) > room) {
        throw invalid("decompression limit exceeded");
      }
      const auto begin = data.begin() + static_cast<std::ptrdiff_t>(start + 4);
      output.insert(output.end(), begin, begin + static_cast<std::ptrdiff_t>(length));
      reader.advance(static_cast<std::size_t>(length) + 4);
    } else {
      const Huffman* literal = nullptr;
      const Huffman* distance = nullptr;
      Huffman dynamic_literal;
      Huffman dynamic_distance;

      if (type == 1) {
        literal = &fixed_literal;
        distance = &fixed_distance;
      } else if (type == 2) {
        const int literal_count = static_cast<int>(reader.bits(5)) + 257;
        const int distance_count = static_cast<int>(reader.bits(5)) + 1;
        const int code_count = static_cast<int>(reader.bits(4)) + 4;
        if (!reader.ok()) throw invalid("truncated deflate header");
        if (literal_count > 286 || distance_count > 32) {
          throw invalid("invalid deflate code counts");
        }

        constexpr std::array<int, 19> kCodeOrder = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                    11, 4,  12, 3, 13, 2, 14, 1, 15};
        std::array<std::uint8_t, 19> code_lengths{};
        for (int i = 0; i < code_count; ++i) {
          code_lengths[static_cast<std::size_t>(kCodeOrder[static_cast<std::size_t>(i)])] =
              static_cast<std::uint8_t>(reader.bits(3));
        }
        if (!reader.ok()) throw invalid("truncated deflate code lengths");
        Huffman code_huffman;
        if (!build_huffman(code_huffman, code_lengths.data(), 19)) {
          throw invalid("invalid deflate code length tree");
        }

        const int total = literal_count + distance_count;
        std::array<std::uint8_t, 288 + 32> lengths{};
        int index = 0;
        while (index < total) {
          const int symbol = huffman_decode(reader, code_huffman);
          if (symbol < 0) throw invalid("invalid deflate code length symbol");
          if (symbol < 16) {
            lengths[static_cast<std::size_t>(index++)] = static_cast<std::uint8_t>(symbol);
            continue;
          }
          int repeat = 0;
          std::uint8_t value = 0;
          if (symbol == 16) {
            if (index == 0) throw invalid("deflate repeat with no previous length");
            value = lengths[static_cast<std::size_t>(index - 1)];
            repeat = 3 + static_cast<int>(reader.bits(2));
          } else if (symbol == 17) {
            repeat = 3 + static_cast<int>(reader.bits(3));
          } else if (symbol == 18) {
            repeat = 11 + static_cast<int>(reader.bits(7));
          } else {
            throw invalid("invalid deflate code length symbol");
          }
          if (index + repeat > total) throw invalid("deflate code length repeat overflows");
          for (int i = 0; i < repeat; ++i) {
            lengths[static_cast<std::size_t>(index++)] = value;
          }
        }
        if (!reader.ok()) throw invalid("truncated deflate code lengths");
        if (!build_huffman(dynamic_literal, lengths.data(), literal_count) ||
            !build_huffman(dynamic_distance, lengths.data() + literal_count, distance_count)) {
          throw invalid("invalid deflate Huffman tree");
        }
        literal = &dynamic_literal;
        distance = &dynamic_distance;
      } else {
        throw invalid("invalid deflate block type");
      }

      for (;;) {
        const int symbol = huffman_decode(reader, *literal);
        if (symbol < 0) throw invalid("invalid deflate literal symbol");
        if (symbol < 256) {
          emit(static_cast<std::uint8_t>(symbol));
          continue;
        }
        if (symbol == 256) break;
        if (symbol < 257 || symbol > 285) throw invalid("invalid deflate length symbol");

        const std::size_t length_index = static_cast<std::size_t>(symbol - 257);
        const int length =
            kLengthBase[length_index] + static_cast<int>(reader.bits(kLengthExtra[length_index]));

        const int distance_symbol = huffman_decode(reader, *distance);
        if (distance_symbol < 0 || distance_symbol > 29) {
          throw invalid("invalid deflate distance symbol");
        }
        const std::size_t distance_index = static_cast<std::size_t>(distance_symbol);
        const int back = kDistanceBase[distance_index] +
                         static_cast<int>(reader.bits(kDistanceExtra[distance_index]));
        if (!reader.ok()) throw invalid("truncated deflate stream");
        if (static_cast<std::size_t>(back) > output.size()) {
          throw invalid("deflate distance beyond output");
        }
        for (int i = 0; i < length; ++i) {
          emit(output[output.size() - static_cast<std::size_t>(back)]);
        }
      }
      if (!reader.ok()) throw invalid("truncated deflate stream");
    }

    if (final_block) break;
  }

  reader.align();
  if (!reader.ok()) throw invalid("truncated deflate stream");
  return reader.pos();
}

// Stored (uncompressed) DEFLATE blocks: a valid stream that every inflater
// accepts, including Java's. Larger than real deflate, but exact and simple.
[[nodiscard]] std::vector<std::uint8_t> deflate_stored(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> output;
  output.reserve(bytes.size() + (bytes.size() / 65535 + 1) * 5);
  std::size_t position = 0;
  do {
    const std::size_t chunk = std::min<std::size_t>(65535, bytes.size() - position);
    const bool final_block = position + chunk == bytes.size();
    output.push_back(final_block ? 1U : 0U);
    output.push_back(static_cast<std::uint8_t>(chunk & 0xFFU));
    output.push_back(static_cast<std::uint8_t>((chunk >> 8) & 0xFFU));
    const auto complement = static_cast<std::uint16_t>(~static_cast<std::uint16_t>(chunk));
    output.push_back(static_cast<std::uint8_t>(complement & 0xFFU));
    output.push_back(static_cast<std::uint8_t>((complement >> 8) & 0xFFU));
    const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(position);
    output.insert(output.end(), begin, begin + static_cast<std::ptrdiff_t>(chunk));
    position += chunk;
  } while (position < bytes.size());
  return output;
}

// ---------------------------------------------------------------------------
// zlib (RFC 1950) and gzip (RFC 1952)
// ---------------------------------------------------------------------------

[[nodiscard]] std::vector<std::uint8_t> zlib_decode(std::span<const std::uint8_t> bytes,
                                                    std::size_t max_output) {
  if (bytes.size() < 2) throw invalid("truncated zlib header");
  const std::uint8_t cmf = bytes[0];
  const std::uint8_t flg = bytes[1];
  if ((cmf & 0x0FU) != 8U) throw invalid("unsupported zlib compression method");
  if ((cmf >> 4) > 7U) throw invalid("invalid zlib window size");
  if ((static_cast<int>(cmf) * 256 + flg) % 31 != 0) throw invalid("invalid zlib header check");
  if ((flg & 0x20U) != 0U) throw invalid("zlib preset dictionary is not supported");

  std::vector<std::uint8_t> output;
  const std::size_t consumed = inflate_raw(bytes.subspan(2), max_output, output);
  const std::size_t trailer = 2 + consumed;
  if (trailer + 4 > bytes.size()) throw invalid("truncated zlib trailer");
  const std::uint32_t expected = (static_cast<std::uint32_t>(bytes[trailer]) << 24) |
                                 (static_cast<std::uint32_t>(bytes[trailer + 1]) << 16) |
                                 (static_cast<std::uint32_t>(bytes[trailer + 2]) << 8) |
                                 static_cast<std::uint32_t>(bytes[trailer + 3]);
  if (adler32(output) != expected) throw invalid("zlib adler32 mismatch");
  return output;
}

[[nodiscard]] std::vector<std::uint8_t> zlib_encode(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> output;
  output.reserve(bytes.size() + 11);
  output.push_back(0x78); // deflate, 32 KiB window
  output.push_back(0x01); // no preset dictionary, check bits for 0x7801
  const std::vector<std::uint8_t> payload = deflate_stored(bytes);
  output.insert(output.end(), payload.begin(), payload.end());
  const std::uint32_t checksum = adler32(bytes);
  output.push_back(static_cast<std::uint8_t>((checksum >> 24) & 0xFFU));
  output.push_back(static_cast<std::uint8_t>((checksum >> 16) & 0xFFU));
  output.push_back(static_cast<std::uint8_t>((checksum >> 8) & 0xFFU));
  output.push_back(static_cast<std::uint8_t>(checksum & 0xFFU));
  return output;
}

[[nodiscard]] std::vector<std::uint8_t> gzip_decode(std::span<const std::uint8_t> bytes,
                                                    std::size_t max_output) {
  std::vector<std::uint8_t> result;
  std::size_t offset = 0;
  bool saw_member = false;

  while (offset < bytes.size()) {
    if (bytes.size() - offset < 2 || bytes[offset] != 0x1FU || bytes[offset + 1] != 0x8BU) {
      // Trailing zero padding after the last member is harmless.
      bool only_zeroes = true;
      for (std::size_t i = offset; i < bytes.size(); ++i) {
        if (bytes[i] != 0) {
          only_zeroes = false;
          break;
        }
      }
      if (only_zeroes) break;
      throw invalid("invalid gzip magic");
    }
    if (bytes.size() - offset < 10) throw invalid("truncated gzip header");
    if (bytes[offset + 2] != 8U) throw invalid("unsupported gzip compression method");
    const std::uint8_t flags = bytes[offset + 3];
    std::size_t position = offset + 10;

    if ((flags & 0x04U) != 0U) {
      if (position + 2 > bytes.size()) throw invalid("truncated gzip extra field");
      const std::size_t extra = bytes[position] | (bytes[position + 1] << 8);
      position += 2;
      if (extra > bytes.size() - position) throw invalid("truncated gzip extra field");
      position += extra;
    }
    if ((flags & 0x08U) != 0U) {
      while (position < bytes.size() && bytes[position] != 0) ++position;
      if (position >= bytes.size()) throw invalid("truncated gzip file name");
      ++position;
    }
    if ((flags & 0x10U) != 0U) {
      while (position < bytes.size() && bytes[position] != 0) ++position;
      if (position >= bytes.size()) throw invalid("truncated gzip comment");
      ++position;
    }
    if ((flags & 0x02U) != 0U) {
      if (position + 2 > bytes.size()) throw invalid("truncated gzip header checksum");
      position += 2;
    }

    std::vector<std::uint8_t> member;
    const std::size_t room = max_output > result.size() ? max_output - result.size() : 0;
    const std::size_t consumed = inflate_raw(bytes.subspan(position), room, member);
    const std::size_t trailer = position + consumed;
    if (trailer + 8 > bytes.size()) throw invalid("truncated gzip trailer");
    const std::uint32_t expected_crc = static_cast<std::uint32_t>(bytes[trailer]) |
                                       (static_cast<std::uint32_t>(bytes[trailer + 1]) << 8) |
                                       (static_cast<std::uint32_t>(bytes[trailer + 2]) << 16) |
                                       (static_cast<std::uint32_t>(bytes[trailer + 3]) << 24);
    const std::uint32_t expected_size = static_cast<std::uint32_t>(bytes[trailer + 4]) |
                                        (static_cast<std::uint32_t>(bytes[trailer + 5]) << 8) |
                                        (static_cast<std::uint32_t>(bytes[trailer + 6]) << 16) |
                                        (static_cast<std::uint32_t>(bytes[trailer + 7]) << 24);
    if (crc32(member) != expected_crc) throw invalid("gzip crc32 mismatch");
    if (static_cast<std::uint32_t>(member.size() & 0xFFFFFFFFU) != expected_size) {
      throw invalid("gzip uncompressed size mismatch");
    }
    result.insert(result.end(), member.begin(), member.end());
    offset = trailer + 8;
    saw_member = true;
  }

  if (!saw_member) throw invalid("empty gzip stream");
  return result;
}

[[nodiscard]] std::vector<std::uint8_t> gzip_encode(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> output;
  output.reserve(bytes.size() + 23);
  output.insert(output.end(), {0x1F, 0x8B, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF});
  const std::vector<std::uint8_t> payload = deflate_stored(bytes);
  output.insert(output.end(), payload.begin(), payload.end());
  const std::uint32_t checksum = crc32(bytes);
  for (int shift = 0; shift < 32; shift += 8) {
    output.push_back(static_cast<std::uint8_t>((checksum >> shift) & 0xFFU));
  }
  const auto size = static_cast<std::uint32_t>(bytes.size() & 0xFFFFFFFFU);
  for (int shift = 0; shift < 32; shift += 8) {
    output.push_back(static_cast<std::uint8_t>((size >> shift) & 0xFFU));
  }
  return output;
}

} // namespace

namespace {

// Process-wide, like vanilla's RegionFileVersion: `configure` changes the
// codec for every region file written afterwards.
std::atomic<std::uint8_t>& selected_compression() {
  static std::atomic<std::uint8_t> selected{static_cast<std::uint8_t>(Compression::Zlib)};
  return selected;
}

} // namespace

Compression RegionFileVersion::selected() {
  return compression_from_u8(selected_compression().load(std::memory_order_relaxed));
}

bool RegionFileVersion::configure(std::string_view name) {
  for (std::size_t i = 0; i < kRegionFileNames.size(); ++i) {
    if (kRegionFileNames[i] == name) {
      set(static_cast<Compression>(i + 1));
      return true;
    }
  }
  return false;
}

void RegionFileVersion::set(Compression compression) {
  selected_compression().store(static_cast<std::uint8_t>(compression), std::memory_order_relaxed);
}

void compression_decode_into(Compression compression, std::span<const std::uint8_t> bytes,
                             std::size_t max_output, std::vector<std::uint8_t>& output) {
  switch (compression) {
    case Compression::None:
      if (bytes.size() > max_output - std::min(max_output, output.size())) {
        throw invalid("decompression limit exceeded");
      }
      output.insert(output.end(), bytes.begin(), bytes.end());
      return;
    case Compression::Gzip: {
      std::vector<std::uint8_t> decoded = gzip_decode(bytes, max_output - std::min(max_output, output.size()));
      output.insert(output.end(), decoded.begin(), decoded.end());
      return;
    }
    case Compression::Zlib: {
      // A zlib stream has no concatenation; decode it into a fresh buffer so
      // `output` only grows once the whole stream is valid.
      std::vector<std::uint8_t> decoded =
          zlib_decode(bytes, max_output - std::min(max_output, output.size()));
      output.insert(output.end(), decoded.begin(), decoded.end());
      return;
    }
    case Compression::Lz4:
      throw invalid("LZ4 region compression is not implemented yet");
  }
  throw invalid("unsupported region compression");
}

std::vector<std::uint8_t> compression_decode(Compression compression,
                                             std::span<const std::uint8_t> bytes,
                                             std::size_t max_output) {
  std::vector<std::uint8_t> output;
  compression_decode_into(compression, bytes, max_output, output);
  return output;
}

std::vector<std::uint8_t> compression_encode(Compression compression,
                                             std::span<const std::uint8_t> bytes) {
  switch (compression) {
    case Compression::None:
      return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
    case Compression::Gzip:
      return gzip_encode(bytes);
    case Compression::Zlib:
      return zlib_encode(bytes);
    case Compression::Lz4:
      throw invalid("LZ4 region compression is not implemented yet");
  }
  throw invalid("unsupported region compression");
}

} // namespace facile::world
