#include "facile/protocol/packet_handshake.hpp"

#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

int main() {
  namespace p = facile::protocol;
  const auto fail = [](const char* message) -> int {
    std::cerr << message << '\n';
    return 1;
  };

  // Rust test intention_bytes: id 0, VarInt 777, StrN<255> "localhost",
  // big-endian 25565, VarInt LOGIN.
  const p::Intention handshake{777, "localhost", 25565, p::LOGIN};
  const auto body = p::Serverbound::intention(handshake).encode();
  const std::vector<std::uint8_t> expected{0x00, 0x89, 0x06, 0x09, 0x6c, 0x6f, 0x63, 0x61,
                                           0x6c, 0x68, 0x6f, 0x73, 0x74, 0x63, 0xdd, 0x02};
  if (body != expected) return fail("handshake bytes");

  const std::vector<std::uint8_t> payload(body.begin() + 1, body.end());
  const auto decoded = p::decode_intention(0, payload, p::VANILLA_HOST_LIMIT);
  if (!decoded || !(decoded.value == handshake)) return fail("decoded fields");

  const auto wrong_id = p::decode_intention(1, payload, p::VANILLA_HOST_LIMIT);
  if (wrong_id || wrong_id.error.find("expected a handshake, got packet 1") == std::string::npos)
    return fail("wrong packet id");

  std::vector<std::uint8_t> trailing = payload;
  trailing.push_back(0x00);
  const auto extra = p::decode_intention(0, trailing, p::VANILLA_HOST_LIMIT);
  if (extra || extra.error.find("1 extra bytes") == std::string::npos) return fail("extra bytes");

  // The proxy-aware decoder accepts 32767 host chars; the vanilla codec does not.
  const std::string long_host(p::PROXY_HOST_LIMIT, 'a');
  const auto long_body = p::Serverbound::intention({777, long_host, 25565, p::LOGIN}).encode();
  const std::span<const std::uint8_t> long_payload(long_body.data() + 1, long_body.size() - 1);
  const auto vanilla_limit = p::decode_intention(0, long_payload, p::VANILLA_HOST_LIMIT);
  if (vanilla_limit || vanilla_limit.error.find("elements is more than allowed") == std::string::npos)
    return fail("vanilla host limit");
  const auto proxy_limit = p::decode_intention(0, long_payload, p::PROXY_HOST_LIMIT);
  if (!proxy_limit || proxy_limit.value.host != long_host) return fail("proxy host limit");

  const std::string too_long(p::PROXY_HOST_LIMIT + 1, 'a');
  const auto over_body = p::Intention{777, too_long, 25565, p::LOGIN}.encode_payload();
  const auto over_limit = p::decode_intention(0, over_body, p::PROXY_HOST_LIMIT);
  // Byte length 32768 fits max*3, so Rust rejects on UTF-16 unit count instead.
  if (over_limit || over_limit.error.find("string longer than 32767 chars") == std::string::npos)
    return fail("over proxy host limit");

  // Unknown ids keep their number and bytes, as packet_enum!'s Unknown does.
  const std::vector<std::uint8_t> raw{0xAA, 0xBB};
  const auto unknown = p::Serverbound::decode(5, raw);
  if (!unknown || unknown.value.kind != p::Serverbound::Kind::Unknown || unknown.value.id() != 5 ||
      unknown.value.unknown_payload != raw)
    return fail("unknown packet");
  const std::vector<std::uint8_t> expected_unknown{0x05, 0xAA, 0xBB};
  if (unknown.value.encode() != expected_unknown) return fail("unknown packet bytes");

  // Negative VarInts use five bytes: -1 is ff ff ff ff 0f.
  const auto negative = p::Intention{777, "localhost", 25565, -1}.encode_payload();
  const std::vector<std::uint8_t> tail(negative.end() - 5, negative.end());
  const std::vector<std::uint8_t> expected_tail{0xFF, 0xFF, 0xFF, 0xFF, 0x0F};
  if (tail != expected_tail) return fail("negative varint bytes");
  const auto negative_back = p::decode_intention(0, negative, p::VANILLA_HOST_LIMIT);
  if (!negative_back || negative_back.value.intent != -1) return fail("negative varint decode");

  // Utf8String counts UTF-16 units: U+1F600 is four bytes but two chars.
  const std::string emoji = "\xF0\x9F\x98\x80";
  const auto emoji_payload = p::Intention{777, emoji, 25565, p::STATUS}.encode_payload();
  const auto fits = p::decode_intention(0, emoji_payload, 2);
  if (!fits || fits.value.host != emoji) return fail("surrogate pair host");
  const auto too_few_units = p::decode_intention(0, emoji_payload, 1);
  if (too_few_units) return fail("surrogate pair limit");

  // A port split across the end of the payload reports the missing bytes.
  const std::vector<std::uint8_t> truncated(payload.begin(), payload.end() - 2);
  const auto short_port = p::decode_intention(0, truncated, p::VANILLA_HOST_LIMIT);
  if (short_port || short_port.error.find("needed 2 bytes, 1 left") == std::string::npos)
    return fail("truncated port");

  std::cout << "ok\n";
  return 0;
}
