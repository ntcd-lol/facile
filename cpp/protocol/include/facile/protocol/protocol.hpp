#pragma once

#include <cstdint>
#include <string_view>

namespace facile::protocol {

// Target protocol for Minecraft Java Edition 26.3 (Horizon parity baseline).
inline constexpr std::int32_t kProtocolVersion = 777;

enum class ConnectionState : std::uint8_t {
  Handshake = 0,
  Status = 1,
  Login = 2,
  Configuration = 3,
  Play = 4,
};

// Bootstrap protocol module scaffold for the C++ rewrite.
// Future: codecs, packet registry/serialization, framing, encryption/compression, state machines.
[[nodiscard]] inline std::string_view state_name(ConnectionState state) {
  switch (state) {
  case ConnectionState::Handshake: return "handshake";
  case ConnectionState::Status: return "status";
  case ConnectionState::Login: return "login";
  case ConnectionState::Configuration: return "configuration";
  case ConnectionState::Play: return "play";
  default: return "unknown";
  }
}

} // namespace facile::protocol
