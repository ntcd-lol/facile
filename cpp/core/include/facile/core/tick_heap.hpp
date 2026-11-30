#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace facile::core {

namespace detail {

// Rust's Ordering is a sign; accept int-like and std::*_ordering comparator results.
template <class Ordering>
[[nodiscard]] constexpr int ordering_sign(Ordering ordering) noexcept {
  return ordering < 0 ? -1 : (ordering > 0 ? 1 : 0);
}

} // namespace detail

// Array heap with the pinned JDK PriorityQueue's equal-key and iterator-removal behavior.
// The comparator is supplied per operation, as in the Rust Heap<T>: it is never stored.
template <class T>
class Heap {
public:
  using value_type = T;

  std::vector<T> values;

  Heap() = default;
  explicit Heap(std::vector<T> initial) : values(std::move(initial)) {}

  [[nodiscard]] std::optional<T> peek() const {
    return values.empty() ? std::nullopt : std::optional<T>(values.front());
  }

  template <class Compare>
  void push(T value, Compare compare) {
    values.push_back(value);
    up(values.size() - 1, value, compare);
  }

  template <class Compare>
  [[nodiscard]] std::optional<T> pop(Compare compare) {
    const auto first = peek();
    if (!first) return std::nullopt;
    const T last = values.back();
    values.pop_back();
    if (!values.empty()) down(0, last, compare);
    return first;
  }

  template <class Predicate, class Compare>
  void remove_if(Predicate predicate, Compare compare) {
    std::size_t cursor = 0;
    std::deque<T> moved;
    while (cursor < values.size()) {
      const T value = values[cursor];
      ++cursor;
      if (!predicate(value)) continue;
      // A displaced value must be re-tested: it can land ahead of the cursor.
      const auto displaced = remove_at(cursor - 1, compare);
      if (displaced) {
        moved.push_back(*displaced);
      } else {
        --cursor;
      }
    }
    while (!moved.empty()) {
      const T value = moved.front();
      moved.pop_front();
      if (!predicate(value)) continue;
      const auto it = std::find(values.begin(), values.end(), value);
      if (it != values.end()) remove_at(static_cast<std::size_t>(it - values.begin()), compare);
    }
  }

private:
  template <class Compare>
  std::size_t up(std::size_t index, const T& value, const Compare& compare) {
    while (index > 0) {
      const std::size_t parent = (index - 1) / 2;
      // Equal keys stop the climb: insertion order is observable.
      if (detail::ordering_sign(compare(value, values[parent])) >= 0) break;
      values[index] = values[parent];
      index = parent;
    }
    values[index] = value;
    return index;
  }

  template <class Compare>
  std::size_t down(std::size_t index, const T& value, const Compare& compare) {
    const std::size_t half = values.size() / 2;
    while (index < half) {
      std::size_t child = index * 2 + 1;
      const std::size_t right = child + 1;
      if (right < values.size() && detail::ordering_sign(compare(values[child], values[right])) > 0) {
        child = right;
      }
      // Equal keys keep the left child and stop the descent.
      if (detail::ordering_sign(compare(value, values[child])) <= 0) break;
      values[index] = values[child];
      index = child;
    }
    values[index] = value;
    return index;
  }

  template <class Compare>
  [[nodiscard]] std::optional<T> remove_at(std::size_t index, const Compare& compare) {
    if (values.empty()) return std::nullopt;
    const T last = values.back();
    values.pop_back();
    if (index == values.size()) return std::nullopt;
    // JDK removeAt: sift the last value down, then up; a further up means a
    // different value was displaced into this slot and needs re-checking.
    const std::size_t down_index = down(index, last, compare);
    if (down_index == index && up(index, last, compare) != index) return last;
    return std::nullopt;
  }
};

} // namespace facile::core
