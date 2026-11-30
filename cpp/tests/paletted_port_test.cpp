#include "facile/core/paletted.hpp"

#include <iostream>

int main() {
  using namespace facile::core;
  PalettedStrategy blocks = PalettedStrategy::blocks(15); // global_bits for 26.3-ish
  PalettedContainer c(blocks, 0);
  if (c.bits() != 0 || c.palette_len() != 1 || c.is_global()) return 1;
  if (c.get(0) != 0) return 1;

  // Fill with many distinct values to trigger list growth and global palette.
  PalettedContainer p(PalettedStrategy::blocks(15), 0);
  // Set every entry to a unique value (4096 distinct) -> global.
  for (std::size_t i = 0; i < blocks.entries(); ++i) {
    p.set(i, static_cast<std::uint32_t>(i + 1));
  }
  // Verify values round-trip.
  for (std::size_t i = 0; i < blocks.entries(); ++i) {
    if (p.get(i) != i + 1) { std::cerr << "get " << i << "=" << p.get(i) << "\n"; return 1; }
  }
  std::vector<std::uint32_t> out;
  p.unpack(out);
  if (out.size() != blocks.entries()) return 1;
  for (std::size_t i = 0; i < out.size(); ++i) if (out[i] != i + 1) { std::cerr << "unpack\n"; return 1; }

  // Single-value container.
  PalettedContainer single(PalettedStrategy::blocks(15), 42);
  if (single.get(100) != 42) return 1;
  // setAndGet returns old single value.
  auto old = single.set(100, 7);
  if (old != 42) { std::cerr << "old single\n"; return 1; }
  if (single.get(100) != 7) { std::cerr << "after set\n"; return 1; }

  // Biomes strategy entries.
  PalettedContainer biome(PalettedStrategy::biomes(6), 0);
  if (biome.strategy().entries() != 64) return 1;

  std::cout << "ok\n";
  return 0;
}
