#include "facile/platform/platform.hpp"

#include <thread>

namespace facile::platform {

std::size_t hardware_concurrency() {
  auto hc = std::thread::hardware_concurrency();
  return hc == 0 ? 1u : static_cast<std::size_t>(hc);
}

} // namespace facile::platform
