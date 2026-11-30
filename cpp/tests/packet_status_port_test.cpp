#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "facile/protocol/packet_status.hpp"

namespace fp = facile::protocol;

namespace {

bool check(bool condition, std::string_view message) {
  if (!condition) std::cerr << "FAIL: " << message << '\n';
  return condition;
}

std::vector<std::uint8_t> tail(const std::vector<std::uint8_t>& bytes) {
  return std::vector<std::uint8_t>(bytes.begin() + 1, bytes.end());
}

} // namespace

int main() {
  const std::string_view json = "{\"version\":{}}"; // 14 bytes, as in status.rs

  // StatusResponse: clientbound id 0 (VarInt), then VarInt byte length + UTF-8.
  const std::vector<std::uint8_t> status_wire{
      0x00, 0x0E, 0x7B, 0x22, 0x76, 0x65, 0x72, 0x73,
      0x69, 0x6F, 0x6E, 0x22, 0x3A, 0x7B, 0x7D, 0x7D};
  const auto status = fp::Clientbound(fp::StatusResponse{std::string(json)});
  if (!check(status.encode() == status_wire, "status response wire bytes")) return 1;

  const auto decoded_status = fp::Clientbound::decode(0, tail(status_wire));
  if (!check(decoded_status.ok() && decoded_status.value.id() == 0 &&
                 decoded_status.value.name() == "StatusResponse" &&
                 std::get<fp::StatusResponse>(decoded_status.value.packet).json == json,
             "status response decode")) return 1;

  // PongResponse: clientbound id 1, then a big-endian i64.
  const std::vector<std::uint8_t> pong_wire{
      0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7B};
  if (!check(fp::Clientbound(fp::Ping{123}).encode() == pong_wire,
             "pong wire bytes")) return 1;

  const std::vector<std::uint8_t> negative{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB};
  const auto decoded_pong = fp::Clientbound::decode(1, negative);
  if (!check(decoded_pong.ok() && decoded_pong.value.id() == 1 &&
                 decoded_pong.value.name() == "PongResponse" &&
                 std::get<fp::Ping>(decoded_pong.value.packet).time == -5,
             "pong decode of -5")) return 1;

  // StatusRequest: serverbound id 0, empty body.
  if (!check(fp::Serverbound(fp::Empty{}).encode() == std::vector<std::uint8_t>{0x00},
             "status request wire bytes")) return 1;
  const auto decoded_request = fp::Serverbound::decode(0, {});
  if (!check(decoded_request.ok() && decoded_request.value.id() == 0 &&
                 decoded_request.value.name() == "StatusRequest" &&
                 std::holds_alternative<fp::Empty>(decoded_request.value.packet),
             "status request decode")) return 1;

  // PingRequest: serverbound id 1, big-endian i64.
  const std::vector<std::uint8_t> ping_wire{
      0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB};
  if (!check(fp::Serverbound(fp::Ping{-5}).encode() == ping_wire,
             "ping request wire bytes")) return 1;
  const std::vector<std::uint8_t> positive{0, 0, 0, 0, 0, 0, 0, 0x7B};
  const auto decoded_ping = fp::Serverbound::decode(1, positive);
  if (!check(decoded_ping.ok() &&
                 std::get<fp::Ping>(decoded_ping.value.packet).time == 123,
             "ping request decode")) return 1;

  // A packet larger than its codec is rejected, with the enum name in the error.
  std::vector<std::uint8_t> oversized = tail(status_wire);
  oversized.push_back(0);
  const auto rejected = fp::Clientbound::decode(0, oversized);
  if (!check(!rejected.ok() &&
                 rejected.error == "packet 0 (Clientbound) was larger than expected: 1 extra bytes",
             "oversized status response rejected")) return 1;

  // Unmodelled ids keep their raw payload and VarInt id.
  const std::vector<std::uint8_t> unknown_body{0xAA, 0xBB};
  const auto unknown = fp::Serverbound::decode(42, unknown_body);
  const auto unknown_packet = fp::UnknownPayload{42, unknown_body};
  if (!check(unknown.ok() && unknown.value.id() == 42 &&
                 unknown.value.name() == "Unknown" &&
                 std::get<fp::UnknownPayload>(unknown.value.packet) == unknown_packet &&
                 unknown.value.encode() == std::vector<std::uint8_t>{0x2A, 0xAA, 0xBB},
             "unknown serverbound packet")) return 1;

  // STRING_UTF8 allows 32767 Java chars: 32767 ASCII bytes, or 16384 emoji
  // (4 UTF-8 bytes / 2 UTF-16 units each). One more char is refused.
  const std::string ascii(32767, 'a');
  std::vector<std::uint8_t> ascii_body{0xFF, 0xFF, 0x01}; // VarInt 32767
  ascii_body.insert(ascii_body.end(), ascii.begin(), ascii.end());
  const auto max_status = fp::Clientbound::decode(0, ascii_body);
  const std::string too_long(32768, 'a');
  std::vector<std::uint8_t> long_body{0x80, 0x80, 0x02}; // VarInt 32768
  long_body.insert(long_body.end(), too_long.begin(), too_long.end());
  const auto too_long_result = fp::Clientbound::decode(0, long_body);
  const std::string emoji = "\xF0\x9F\x98\x80";
  std::vector<std::uint8_t> emoji_body{0x80, 0x80, 0x04}; // VarInt 65536
  for (int i = 0; i < 16384; ++i) emoji_body.insert(emoji_body.end(), emoji.begin(), emoji.end());
  const auto emoji_result = fp::Clientbound::decode(0, emoji_body);
  if (!check(max_status.ok() &&
                 std::get<fp::StatusResponse>(max_status.value.packet).json.size() == 32767 &&
                 max_status.value.encode()[1] == 0xFF &&
                 !too_long_result.ok() &&
                 too_long_result.error == "string longer than 32767 chars" &&
                 !emoji_result.ok() &&
                 emoji_result.error == "string longer than 32767 chars",
             "UTF-16 string length limit")) return 1;

  std::cout << "ok\n";
  return 0;
}
