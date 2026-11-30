#include "facile/core/packed_storage.hpp"

#include <iostream>

int main() {
  using namespace facile::core;
  // Basic packing round-trip.
  PackedStorage s = PackedStorage::create(4, 16);
  for (std::size_t i = 0; i < 16; ++i) s.set(i, static_cast<std::uint32_t>(i % 16));
  auto unpacked = s.unpack();
  if (unpacked.size() != 16) return 1;
  for (std::size_t i = 0; i < 16; ++i) if (unpacked[i] != i % 16) { std::cerr << "unpack\n"; return 1; }

  // Checked set returns old, rejects too-large, rejects out-of-range before mutation.
  PackedStorage p = PackedStorage::create(4, 4);
  p.set(0, 5);
  if (p.set(0, 6) != 5) { std::cerr << "old\n"; return 1; }
  if (p.get(0) != 6) { std::cerr << "get\n"; return 1; }
  try { p.set(0, 100); std::cerr << "should reject value\n"; return 1; } catch (const std::invalid_argument&) {}
  if (p.get(0) != 6) { std::cerr << "mutation on reject\n"; return 1; }
  try { p.set(99, 1); std::cerr << "should reject oob\n"; return 1; } catch (const std::out_of_range&) {}

  // fill doubling.
  PackedStorage f = PackedStorage::create(4, 16);
  f.fill(1);
  auto vals = f.unpack();
  for (auto v : vals) if (v != 1) { std::cerr << "fill\n"; return 1; }

  // storage_len/ceil_log2.
  if (storage_len(4, 16) != 1) return 1;       // 16 entries / 16 per word
  if (storage_len(4, 17) != 2) return 1;
  if (storage_len(1, 64) != 1) return 1;
  if (ceil_log2(1) != 0 || ceil_log2(2) != 1 || ceil_log2(3) != 2 || ceil_log2(4) != 2 || ceil_log2(5) != 3) return 1;

  // Slot + WordRun parity (ported Rust tests).
  {
    PackedStorage slotted = PackedStorage::create(4, 256);
    Slot slot = slotted.slot_of(10);
    slotted.write_at(slot, 7);
    if (slotted.read_at(slot) != 7 || slotted.read(10) != 7) { std::cerr << "slot\n"; return 1; }
  }
  if (!PackedStorage::create(4, 256).fixed_shift(256)) { std::cerr << "fixed_shift\n"; return 1; }

  // from_words length validation.
  try { PackedStorage::from_words(4, 16, std::vector<std::uint64_t>{}); std::cerr << "from_words len\n"; return 1; }
  catch (const std::invalid_argument&) {}

  std::cout << "ok\n";
  return 0;
}
