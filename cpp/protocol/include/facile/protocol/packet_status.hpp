#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "facile/protocol/protocol.hpp"

namespace facile::protocol {

// ids.rs: status packet ids for protocol 777.
namespace status_ids {
namespace clientbound {
inline constexpr std::int32_t STATUS_RESPONSE = 0;
inline constexpr std::int32_t PONG_RESPONSE = 1;
inline constexpr std::string_view NAMES[] = {"status_response", "pong_response"};
} // namespace clientbound
namespace serverbound {
inline constexpr std::int32_t STATUS_REQUEST = 0;
inline constexpr std::int32_t PING_REQUEST = 1;
inline constexpr std::string_view NAMES[] = {"status_request", "ping_request"};
} // namespace serverbound
} // namespace status_ids

// ByteBufCodecs.STRING_UTF8 counts Java UTF-16 code units, not bytes.
inline constexpr std::size_t kStringMaxChars = 32767;

// packets::Empty
struct Empty {
  friend bool operator==(const Empty&, const Empty&) = default;
};

template <typename T>
struct DecodeResult {
  T value{};
  std::string error;
  [[nodiscard]] bool ok() const noexcept { return error.empty(); }
  [[nodiscard]] explicit operator bool() const noexcept { return ok(); }
};

struct StatusResponse {
  std::string json;
  friend bool operator==(const StatusResponse&, const StatusResponse&) = default;
};

struct Ping {
  std::int64_t time = 0;
  friend bool operator==(const Ping&, const Ping&) = default;
};

// A packet Horizon does not model: id and raw payload.
struct UnknownPayload {
  std::int32_t id = 0;
  std::vector<std::uint8_t> payload;
  friend bool operator==(const UnknownPayload&, const UnknownPayload&) = default;
};

namespace detail {

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> data) noexcept : data_(data) {}

  [[nodiscard]] std::size_t remaining() const noexcept { return data_.size() - pos_; }

  bool byte(std::uint8_t& out, std::string& err) {
    if (pos_ >= data_.size()) {
      err = "needed 1 bytes, 0 left";
      return false;
    }
    out = data_[pos_++];
    return true;
  }

  bool bytes(std::size_t n, std::vector<std::uint8_t>& out, std::string& err) {
    if (remaining() < n) {
      err = "needed " + std::to_string(n) + " bytes, " +
            std::to_string(remaining()) + " left";
      return false;
    }
    out.assign(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
               data_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
    pos_ += n;
    return true;
  }

  // VarInt.read: at most five 7-bit groups, least significant first.
  bool varint(std::int32_t& out, std::string& err) {
    std::uint8_t first = 0;
    if (!byte(first, err)) return false;
    if ((first & 0x80) == 0) {
      out = static_cast<std::int32_t>(first);
      return true;
    }
    std::uint32_t value = first & 0x7F;
    for (int i = 1; i < 5; ++i) {
      std::uint8_t b = 0;
      if (!byte(b, err)) return false;
      value |= static_cast<std::uint32_t>(b & 0x7F) << (7 * i);
      if ((b & 0x80) == 0) {
        out = std::bit_cast<std::int32_t>(value);
        return true;
      }
    }
    err = "VarInt too big";
    return false;
  }

  bool i64(std::int64_t& out, std::string& err) {
    std::uint64_t bits = 0;
    for (int i = 0; i < 8; ++i) {
      std::uint8_t b = 0;
      if (!byte(b, err)) return false;
      bits = (bits << 8) | b;
    }
    out = std::bit_cast<std::int64_t>(bits);
    return true;
  }

 private:
  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
};

class Writer {
 public:
  std::vector<std::uint8_t> data;

  void varint(std::int32_t v) {
    std::uint32_t bits = std::bit_cast<std::uint32_t>(v);
    while ((bits & ~0x7Fu) != 0) {
      data.push_back(static_cast<std::uint8_t>((bits & 0x7Fu) | 0x80u));
      bits >>= 7;
    }
    data.push_back(static_cast<std::uint8_t>(bits));
  }

  void i64(std::int64_t v) {
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(v);
    for (int shift = 56; shift >= 0; shift -= 8) {
      data.push_back(static_cast<std::uint8_t>(bits >> shift));
    }
  }

  void string(std::string_view s) {
    varint(static_cast<std::int32_t>(s.size()));
    data.insert(data.end(), s.begin(), s.end());
  }

  void bytes(std::span<const std::uint8_t> b) {
    data.insert(data.end(), b.begin(), b.end());
  }
};

// Java's replacement UTF-8 decoder (Utf8String.read / packet_utf8): malformed
// input becomes U+FFFD, and non-BMP code points count as two Java chars.
inline std::string decode_packet_utf8(std::string_view in, std::size_t& units) {
  std::string out;
  units = 0;
  std::size_t i = 0;
  const auto replacement = [&](std::size_t consumed) {
    out.append("\xEF\xBF\xBD");
    ++units;
    i += consumed;
  };
  while (i < in.size()) {
    const auto b0 = static_cast<std::uint8_t>(in[i]);
    if (b0 < 0x80) {
      out.push_back(static_cast<char>(b0));
      ++units;
      ++i;
      continue;
    }
    std::size_t need = 0;
    std::uint8_t min_second = 0x80;
    std::uint8_t max_second = 0xBF;
    if (b0 >= 0xC2 && b0 <= 0xDF) need = 2;
    else if (b0 >= 0xE0 && b0 <= 0xEF) {
      need = 3;
      if (b0 == 0xE0) min_second = 0xA0;
      if (b0 == 0xED) max_second = 0x9F;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
      need = 4;
      if (b0 == 0xF0) min_second = 0x90;
      if (b0 == 0xF4) max_second = 0x8F;
    } else {
      replacement(1);
      continue;
    }
    if (i + 1 >= in.size()) {
      replacement(1);
      continue;
    }
    const auto b1 = static_cast<std::uint8_t>(in[i + 1]);
    if (b1 < min_second || b1 > max_second) {
      // Java consumes an encoded surrogate (ED A0..BF) as one replacement.
      if (b0 == 0xED && b1 >= 0xA0 && b1 <= 0xBF) {
        const bool third = i + 2 < in.size() &&
                           (static_cast<std::uint8_t>(in[i + 2]) & 0xC0) == 0x80;
        replacement(third ? 3 : 2);
      } else {
        replacement(1);
      }
      continue;
    }
    bool malformed = false;
    for (std::size_t k = 2; k < need; ++k) {
      if (i + k >= in.size()) {
        replacement(k);
        malformed = true;
        break;
      }
      if ((static_cast<std::uint8_t>(in[i + k]) & 0xC0) != 0x80) {
        replacement(k);
        malformed = true;
        break;
      }
    }
    if (malformed) continue;
    std::uint32_t cp = b0 & (need == 2 ? 0x1Fu : need == 3 ? 0x0Fu : 0x07u);
    for (std::size_t k = 1; k < need; ++k) {
      cp = (cp << 6) | (static_cast<std::uint8_t>(in[i + k]) & 0x3Fu);
    }
    out.append(in.substr(i, need));
    units += cp >= 0x10000 ? 2 : 1;
    i += need;
  }
  return out;
}

inline bool read_string(Reader& r, std::string& out, std::string& err) {
  std::int32_t len = 0;
  if (!r.varint(len, err)) return false;
  if (len < 0) {
    err = "negative count " + std::to_string(len);
    return false;
  }
  const std::size_t max_bytes = kStringMaxChars * 3;
  if (static_cast<std::size_t>(len) > max_bytes) {
    err = std::to_string(len) + " elements is more than allowed " +
          std::to_string(max_bytes);
    return false;
  }
  std::vector<std::uint8_t> bytes;
  if (!r.bytes(static_cast<std::size_t>(len), bytes, err)) return false;
  std::size_t units = 0;
  const std::string utf8(bytes.begin(), bytes.end());
  out = decode_packet_utf8(utf8, units);
  if (units > kStringMaxChars) {
    err = "string longer than " + std::to_string(kStringMaxChars) + " chars";
    return false;
  }
  return true;
}

inline bool read_i64(Reader& r, std::int64_t& out, std::string& err) {
  return r.i64(out, err);
}

template <typename T>
inline DecodeResult<T> decode_error(std::string message) {
  return DecodeResult<T>{{}, std::move(message)};
}

inline std::string oversized(std::int32_t id, std::string_view enum_name,
                             std::size_t extra) {
  return "packet " + std::to_string(id) + " (" + std::string(enum_name) +
         ") was larger than expected: " + std::to_string(extra) + " extra bytes";
}

} // namespace detail

struct Clientbound {
  using Payload = std::variant<StatusResponse, Ping, UnknownPayload>;
  Payload packet;

  Clientbound() : packet(StatusResponse{}) {}
  Clientbound(StatusResponse p) : packet(std::move(p)) {}
  Clientbound(Ping p) : packet(std::move(p)) {}
  Clientbound(UnknownPayload p) : packet(std::move(p)) {}

  [[nodiscard]] std::int32_t id() const noexcept {
    switch (packet.index()) {
    case 0: return status_ids::clientbound::STATUS_RESPONSE;
    case 1: return status_ids::clientbound::PONG_RESPONSE;
    default: return std::get<UnknownPayload>(packet).id;
    }
  }

  [[nodiscard]] std::string_view name() const noexcept {
    switch (packet.index()) {
    case 0: return "StatusResponse";
    case 1: return "PongResponse";
    default: return "Unknown";
    }
  }

  [[nodiscard]] std::vector<std::uint8_t> encode() const {
    detail::Writer w;
    w.varint(id());
    if (const auto* p = std::get_if<StatusResponse>(&packet)) {
      w.string(p->json);
    } else if (const auto* p = std::get_if<Ping>(&packet)) {
      w.i64(p->time);
    } else {
      w.bytes(std::get<UnknownPayload>(packet).payload);
    }
    return std::move(w.data);
  }

  [[nodiscard]] static DecodeResult<Clientbound> decode(
      std::int32_t id, std::span<const std::uint8_t> payload) {
    detail::Reader r(payload);
    std::string err;
    Clientbound out;
    if (id == status_ids::clientbound::STATUS_RESPONSE) {
      StatusResponse p;
      if (!detail::read_string(r, p.json, err)) return detail::decode_error<Clientbound>(std::move(err));
      out = Clientbound(std::move(p));
    } else if (id == status_ids::clientbound::PONG_RESPONSE) {
      Ping p;
      if (!detail::read_i64(r, p.time, err)) return detail::decode_error<Clientbound>(std::move(err));
      out = Clientbound(p);
    } else {
      out = Clientbound(UnknownPayload{id, std::vector<std::uint8_t>(payload.begin(), payload.end())});
      return DecodeResult<Clientbound>{std::move(out), {}};
    }
    if (r.remaining() != 0) {
      return detail::decode_error<Clientbound>(
          detail::oversized(id, "Clientbound", r.remaining()));
    }
    return DecodeResult<Clientbound>{std::move(out), {}};
  }
};

struct Serverbound {
  using Payload = std::variant<Empty, Ping, UnknownPayload>;
  Payload packet;

  Serverbound() : packet(Empty{}) {}
  Serverbound(Empty p) : packet(std::move(p)) {}
  Serverbound(Ping p) : packet(std::move(p)) {}
  Serverbound(UnknownPayload p) : packet(std::move(p)) {}

  [[nodiscard]] std::int32_t id() const noexcept {
    switch (packet.index()) {
    case 0: return status_ids::serverbound::STATUS_REQUEST;
    case 1: return status_ids::serverbound::PING_REQUEST;
    default: return std::get<UnknownPayload>(packet).id;
    }
  }

  [[nodiscard]] std::string_view name() const noexcept {
    switch (packet.index()) {
    case 0: return "StatusRequest";
    case 1: return "PingRequest";
    default: return "Unknown";
    }
  }

  [[nodiscard]] std::vector<std::uint8_t> encode() const {
    detail::Writer w;
    w.varint(id());
    if (const auto* p = std::get_if<Ping>(&packet)) {
      w.i64(p->time);
    } else if (const auto* p = std::get_if<UnknownPayload>(&packet)) {
      w.bytes(p->payload);
    }
    return std::move(w.data);
  }

  [[nodiscard]] static DecodeResult<Serverbound> decode(
      std::int32_t id, std::span<const std::uint8_t> payload) {
    detail::Reader r(payload);
    Serverbound out;
    if (id == status_ids::serverbound::STATUS_REQUEST) {
      out = Serverbound(Empty{});
    } else if (id == status_ids::serverbound::PING_REQUEST) {
      std::string err;
      Ping p;
      if (!detail::read_i64(r, p.time, err)) return detail::decode_error<Serverbound>(std::move(err));
      out = Serverbound(p);
    } else {
      out = Serverbound(UnknownPayload{id, std::vector<std::uint8_t>(payload.begin(), payload.end())});
      return DecodeResult<Serverbound>{std::move(out), {}};
    }
    if (r.remaining() != 0) {
      return detail::decode_error<Serverbound>(
          detail::oversized(id, "Serverbound", r.remaining()));
    }
    return DecodeResult<Serverbound>{std::move(out), {}};
  }
};

} // namespace facile::protocol
