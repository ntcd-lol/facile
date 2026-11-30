#include "facile/core/noise_volume.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>

int main() {
  using namespace facile::core;

  auto expect = [](bool condition, const char* label) {
    if (!condition) {
      std::cerr << label << '\n';
      return false;
    }
    return true;
  };
  auto fail = []() { return 1; };

  constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();

  // Layout Z, X, Y: size 4*3*2, maximum = minimum + sizes*steps - 1.
  auto made = DensityVolume::make({4, 3, 2}, {10, -20, 5}, {2, 3, 4});
  if (!expect(made.ok(), "make") || !expect(made.value->sizes() == DensityVolume::Array3{4, 3, 2}, "sizes") ||
      !expect(made.value->minimum() == DensityVolume::Coords3{10, -20, 5}, "minimum") ||
      !expect(made.value->steps() == DensityVolume::Coords3{2, 3, 4}, "steps") ||
      !expect(made.value->size() == 24u, "size")) return fail();
  const auto& volume = *made.value;

  if (!expect(volume.maximum() == DensityVolume::Coords3{17, -12, 12}, "maximum")) return fail();

  // position[1] + (position[0] + position[2]*sizes[X]) * sizes[Y].
  if (!expect(volume.index({1, 2, 1}) == 17u, "index") ||
      !expect(volume.index({3, 2, 1}) == 23u, "last index") ||
      !expect(!volume.index({4, 0, 0}).has_value(), "index out of range")) return fail();

  if (!expect(volume.block(Axis::Y, 2) == -14, "block") ||
      !expect(volume.block(Axis::Z, 1) == 9, "block z") ||
      !expect(!volume.block(Axis::Y, 3).has_value(), "block out of range")) return fail();

  if (!expect(volume.index_of_block({12, -14, 9}) == 17u, "exact sample") ||
      !expect(!volume.index_of_block({13, -14, 9}).has_value(), "off lattice") ||
      !expect(!volume.index_of_block({20, -14, 9}).has_value(), "past extent") ||
      !expect(!volume.index_of_block({8, -14, 9}).has_value(), "before minimum")) return fail();

  // i32 wrapping: 2147483646 + 2*4 == -2147483642, then -1 for maximum.
  auto wrapped = DensityVolume::make({2, 1, 1}, {kMax - 1, 0, 0}, {4, 1, 1});
  if (!expect(wrapped.ok(), "wrapped make") ||
      !expect(wrapped.value->maximum() == DensityVolume::Coords3{-2147483643, 0, 0}, "wrapped maximum") ||
      !expect(wrapped.value->block(Axis::X, 1) == -2147483646, "wrapped block") ||
      !expect(wrapped.value->index_of_block({-2147483646, 0, 0}) == 1u, "wrapped subtraction")) return fail();

  // 4 * i32::MAX wraps to -4, so the extent is negative and no sample fits.
  auto negative_extent = DensityVolume::make({4, 1, 1}, {0, 0, 0}, {kMax, 1, 1});
  if (!expect(negative_extent.ok(), "extent make") ||
      !expect(negative_extent.value->maximum()[0] == -5, "extent maximum") ||
      !expect(!negative_extent.value->index_of_block({0, 0, 0}).has_value(), "negative extent")) return fail();

  // Rust checks dimensions before steps, then caps the product at i32::MAX.
  auto bad_dims = DensityVolume::make({0, 1, 1}, {0, 0, 0}, {1, 1, 1});
  auto dims_first = DensityVolume::make({1, 0, 1}, {0, 0, 0}, {0, 1, 1});
  auto bad_steps = DensityVolume::make({1, 1, 1}, {0, 0, 0}, {1, 0, 1});
  auto too_large = DensityVolume::make({kMax, 2, 1}, {0, 0, 0}, {1, 1, 1});
  if (!expect(bad_dims.error == DensityError::NonpositiveDimensions, "dimensions error") ||
      !expect(dims_first.error == DensityError::NonpositiveDimensions, "validation order") ||
      !expect(bad_steps.error == DensityError::NonpositiveSteps, "steps error") ||
      !expect(too_large.error == DensityError::VolumeTooLarge, "volume error")) return fail();

  if (!expect(density_error_message(DensityError::VolumeTooLarge) == "density volume exceeds the Java array index domain", "volume message") ||
      !expect(density_error_message(DensityError::BufferTooShort) == "density buffer is smaller than its volume", "buffer message")) return fail();

  std::cout << "ok\n";
  return 0;
}
