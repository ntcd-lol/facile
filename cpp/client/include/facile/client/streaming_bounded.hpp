#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace facile::client::streaming {

// Bounded submission: the light and mesh stages hand the workers only the
// nearest of what is ready.
//
// The nearest `room` of the `candidates`, ordered: the light and mesh stages
// submit bounded work, chosen from everything that is ready each update, so
// what runs is always the nearest of what is left - chosen again, from the
// current centre, as capacity frees, the way vanilla's chunk task queues follow
// the current ticket levels. The selection is O(n); the sort orders only what
// is submitted.
template <typename T>
void nearest_first(std::vector<T>& candidates, std::size_t room) {
  if (candidates.size() > room) {
    std::nth_element(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(room),
                     candidates.end());
    candidates.resize(room);
  }
  std::sort(candidates.begin(), candidates.end());
}

}  // namespace facile::client::streaming
