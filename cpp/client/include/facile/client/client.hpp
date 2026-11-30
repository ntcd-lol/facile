#pragma once

#include <string_view>

namespace facile::client {

// Bootstrap client scaffold. Future: window/input, render extraction, audio, UI, prediction.
class Client {
public:
  [[nodiscard]] std::string_view status() const { return "scaffold"; }
};

} // namespace facile::client
