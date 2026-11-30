#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core {

template <class T, class E>
struct SplineResult {
  std::optional<T> value;
  std::optional<E> error;

  static SplineResult ok(T v) {
    SplineResult result;
    result.value = std::move(v);
    return result;
  }
  static SplineResult err(E e) {
    SplineResult result;
    result.error = std::move(e);
    return result;
  }
  [[nodiscard]] bool is_ok() const { return !error.has_value(); }
  [[nodiscard]] bool is_err() const { return error.has_value(); }
  [[nodiscard]] T& operator*() { return *value; }
  [[nodiscard]] const T& operator*() const { return *value; }
};

enum class SplineError { EmptyPoints, NestingTooDeep, MissingCoordinate, NanConstant };

[[nodiscard]] constexpr std::string_view spline_error_message(SplineError error) {
  switch (error) {
    case SplineError::NanConstant: return "a compiled constant spline cannot be NaN";
    case SplineError::EmptyPoints: return "a multipoint spline requires at least one point";
    case SplineError::NestingTooDeep: return "spline nesting exceeds 256 levels";
    case SplineError::MissingCoordinate: return "spline coordinate has no density sampler";
  }
  return "";
}

enum class SplineIntervalError { NanBound, InvertedBounds, EmptyInput, NanMappedBound };

namespace detail {

[[nodiscard]] inline float java_min(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    const auto bits = std::bit_cast<std::uint32_t>(a) | std::bit_cast<std::uint32_t>(b);
    return std::bit_cast<float>(bits);
  }
  return a <= b ? a : b;
}

[[nodiscard]] inline float java_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    const auto bits = std::bit_cast<std::uint32_t>(a) & std::bit_cast<std::uint32_t>(b);
    return std::bit_cast<float>(bits);
  }
  return a >= b ? a : b;
}

}  // namespace detail

// Conservative interval used by the spline's vanilla range analysis.
struct SplineInterval {
  float min_ = 0.0f;
  float max_ = 0.0f;

  static const SplineInterval& nai() {
    static const SplineInterval value(std::numeric_limits<float>::quiet_NaN(),
                                      std::numeric_limits<float>::quiet_NaN());
    return value;
  }
  static const SplineInterval& infinite() {
    static const SplineInterval value(-std::numeric_limits<float>::infinity(),
                                      std::numeric_limits<float>::infinity());
    return value;
  }

  static SplineResult<SplineInterval, SplineIntervalError> create(float minimum, float maximum) {
    if (maximum < minimum) return SplineResult<SplineInterval, SplineIntervalError>::err(SplineIntervalError::InvertedBounds);
    if (std::isnan(minimum) || std::isnan(maximum))
      return SplineResult<SplineInterval, SplineIntervalError>::err(SplineIntervalError::NanBound);
    // Java caches [0, 1] and canonicalizes negative zero.
    const float lo = (minimum == 0.0f && maximum == 1.0f) ? 0.0f : minimum;
    return SplineResult<SplineInterval, SplineIntervalError>::ok(SplineInterval{lo, maximum});
  }
  static SplineResult<SplineInterval, SplineIntervalError> exact(float value) { return create(value, value); }

  [[nodiscard]] float min() const { return min_; }
  [[nodiscard]] float max() const { return max_; }
  [[nodiscard]] bool is_nai() const { return std::isnan(min_); }
  [[nodiscard]] bool contains(float value) const { return value >= min_ && value <= max_; }
  [[nodiscard]] bool intersects(const SplineInterval& other) const {
    return min_ <= other.max_ && max_ >= other.min_;
  }

  friend bool operator==(const SplineInterval& a, const SplineInterval& b) {
    return (a.is_nai() && b.is_nai()) || (a.min_ == b.min_ && a.max_ == b.max_);
  }

 private:
  SplineInterval(float minimum, float maximum) : min_(minimum), max_(maximum) {}
};

enum class SplineSampleError { BufferTooShort, ExactBufferSizeRequired, CoordinateFailed };

struct SplineContext {
  std::vector<std::vector<float>> scratch;

  template <class T, class E, class F>
  SplineResult<T, E> with_buffer(std::size_t size, F&& sample) {
    std::vector<float> buffer;
    if (!scratch.empty()) {
      buffer = std::move(scratch.back());
      scratch.pop_back();
    }
    buffer.resize(size, 0.0f);
    SplineResult<T, E> result = std::forward<F>(sample)(*this, buffer);
    scratch.push_back(std::move(buffer));
    return result;
  }
};

enum class SplineVolumeError { NonpositiveDimensions, NonpositiveSteps, VolumeTooLarge };

// Strided density volume, laid out Z, X, Y (Y innermost) like vanilla.
struct SplineVolume {
  std::array<std::size_t, 3> sizes{1, 1, 1};
  std::array<std::int32_t, 3> minimum{0, 0, 0};
  std::array<std::int32_t, 3> steps{1, 1, 1};

  static SplineResult<SplineVolume, SplineVolumeError> create(std::array<std::int32_t, 3> sizes,
                                                              std::array<std::int32_t, 3> minimum,
                                                              std::array<std::int32_t, 3> steps) {
    for (std::int32_t size : sizes) {
      if (size <= 0) return SplineResult<SplineVolume, SplineVolumeError>::err(SplineVolumeError::NonpositiveDimensions);
    }
    for (std::int32_t step : steps) {
      if (step <= 0) return SplineResult<SplineVolume, SplineVolumeError>::err(SplineVolumeError::NonpositiveSteps);
    }
    std::size_t size = 1;
    for (std::int32_t extent : sizes) {
      const auto n = static_cast<std::size_t>(extent);
      if (size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) / n)
        return SplineResult<SplineVolume, SplineVolumeError>::err(SplineVolumeError::VolumeTooLarge);
      size *= n;
    }
    return SplineResult<SplineVolume, SplineVolumeError>::ok(SplineVolume{sizes, minimum, steps, size});
  }

  [[nodiscard]] std::size_t size() const { return size_; }
  [[nodiscard]] std::array<std::size_t, 3> extents() const { return sizes; }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const {
    const std::uint32_t base = static_cast<std::uint32_t>(minimum[axis]);
    const std::uint32_t offset = static_cast<std::uint32_t>(index) * static_cast<std::uint32_t>(steps[axis]);
    return static_cast<std::int32_t>(base + offset);
  }

 private:
  std::size_t size_ = 1;
  SplineVolume(std::array<std::int32_t, 3> extents_, std::array<std::int32_t, 3> origin,
               std::array<std::int32_t, 3> strides, std::size_t total)
      : sizes{static_cast<std::size_t>(extents_[0]), static_cast<std::size_t>(extents_[1]),
              static_cast<std::size_t>(extents_[2])},
        minimum(origin),
        steps(strides),
        size_(total) {}
};

struct SplineDensitySampler;
using SplineInputRefs = std::vector<const std::shared_ptr<SplineDensitySampler>*>;

struct SplineDensitySampler {
  virtual ~SplineDensitySampler() = default;

  [[nodiscard]] virtual SplineResult<float, SplineSampleError> sample_value(
      SplineContext&, std::array<std::int32_t, 3>) const = 0;

  [[nodiscard]] virtual std::optional<SplineSampleError> sample_volume(
      SplineContext& context, std::vector<float>& buffer, SplineVolume volume) const {
    if (buffer.size() < volume.size()) return SplineSampleError::BufferTooShort;
    std::size_t index = 0;
    for (std::size_t z = 0; z < volume.sizes[2]; ++z) {
      const std::int32_t bz = volume.coordinate(2, z);
      for (std::size_t x = 0; x < volume.sizes[0]; ++x) {
        const std::int32_t bx = volume.coordinate(0, x);
        for (std::size_t y = 0; y < volume.sizes[1]; ++y) {
          const std::array<std::int32_t, 3> position{bx, volume.coordinate(1, y), bz};
          auto value = sample_value(context, position);
          if (value.error) return value.error;
          buffer[index] = *value.value;
          ++index;
        }
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] virtual std::optional<SplineInputRefs> pointwise_inputs() const { return std::nullopt; }
};

template <class C = std::size_t>
struct CubicSpline;

template <class C = std::size_t>
struct SplinePoint {
  float location = 0.0f;
  CubicSpline<C> value;
  float derivative = 0.0f;

  SplinePoint() = default;
  SplinePoint(float location_, CubicSpline<C> value_, float derivative_)
      : location(location_), value(std::move(value_)), derivative(derivative_) {}
};

template <class C = std::size_t>
struct MultipointSpline {
  C coordinate{};
  std::vector<SplinePoint<C>> points;
  std::size_t depth = 0;

  MultipointSpline() = default;
  MultipointSpline(C coordinate_, std::vector<SplinePoint<C>> points_, std::size_t depth_)
      : coordinate(std::move(coordinate_)), points(std::move(points_)), depth(depth_) {}
};

template <class C>
struct CubicSpline {
  using Node = std::shared_ptr<MultipointSpline<C>>;
  std::variant<float, Node> data{0.0f};

  CubicSpline() = default;

  [[nodiscard]] static CubicSpline constant(float value) {
    CubicSpline spline;
    spline.data = value;
    return spline;
  }
  [[nodiscard]] static CubicSpline from_node(Node node) {
    CubicSpline spline;
    spline.data = std::move(node);
    return spline;
  }

  // Point order is retained, including NaNs and equal locations; ordering
  // constraints belong to serialized definitions, not to this value type.
  [[nodiscard]] static SplineResult<CubicSpline, SplineError> multipoint(C coordinate,
                                                                        std::vector<SplinePoint<C>> points) {
    if (points.empty()) return SplineResult<CubicSpline, SplineError>::err(SplineError::EmptyPoints);
    std::size_t depth = 0;
    for (const auto& point : points) {
      if (const auto* child = std::get_if<Node>(&point.value.data)) {
        depth = std::max(depth, (*child)->depth);
      }
    }
    if (depth + 1 > 256) return SplineResult<CubicSpline, SplineError>::err(SplineError::NestingTooDeep);
    return SplineResult<CubicSpline, SplineError>::ok(from_node(
        std::make_shared<MultipointSpline<C>>(std::move(coordinate), std::move(points), depth + 1)));
  }

  [[nodiscard]] bool is_constant() const { return std::holds_alternative<float>(data); }

  // Vanilla binary search finds the first strictly greater location.
  template <class E, class F>
  [[nodiscard]] SplineResult<float, E> sample(F& coordinate) const {
    const auto* node = std::get_if<Node>(&data);
    if (node == nullptr) return SplineResult<float, E>::ok(std::get<float>(data));

    auto input_result = coordinate((*node)->coordinate);
    if (input_result.error) return SplineResult<float, E>::err(*input_result.error);
    const float input = *input_result.value;

    std::size_t first = 0;
    std::size_t remaining = (*node)->points.size();
    while (remaining != 0) {
      const std::size_t half = remaining / 2;
      const std::size_t middle = first + half;
      if (input < (*node)->points[middle].location) {
        remaining = half;
      } else {
        first = middle + 1;
        remaining -= half + 1;
      }
    }

    if (first == 0 || first == (*node)->points.size()) {
      const std::size_t endpoint = first == 0 ? 0 : first - 1;
      const auto& point = (*node)->points[endpoint];
      auto value = point.value.template sample<E>(coordinate);
      if (value.error) return SplineResult<float, E>::err(*value.error);
      if (point.derivative == 0.0f) return SplineResult<float, E>::ok(*value.value);
      return SplineResult<float, E>::ok(*value.value + point.derivative * (input - point.location));
    }

    const auto& left = (*node)->points[first - 1];
    const auto& right = (*node)->points[first];
    const float width = right.location - left.location;
    const float alpha = (input - left.location) / width;
    auto left_value = left.value.template sample<E>(coordinate);
    if (left_value.error) return SplineResult<float, E>::err(*left_value.error);
    auto right_value = right.value.template sample<E>(coordinate);
    if (right_value.error) return SplineResult<float, E>::err(*right_value.error);
    const float left_correction = left.derivative * width - (*right_value.value - *left_value.value);
    const float right_correction = -right.derivative * width + (*right_value.value - *left_value.value);
    const float linear = *left_value.value + alpha * (*right_value.value - *left_value.value);
    const float correction = left_correction + alpha * (right_correction - left_correction);
    return SplineResult<float, E>::ok(linear + (alpha * (1.0f - alpha)) * correction);
  }

  template <class F>
  [[nodiscard]] SplineResult<SplineInterval, SplineIntervalError> range(F& coordinate) const {
    // Rust's `range` wraps an infallible interval lookup in Ok; fallible
    // lookups belong to `try_range`.
    auto infallible = [&](std::size_t id) -> SplineResult<SplineInterval, SplineIntervalError> {
      return SplineResult<SplineInterval, SplineIntervalError>::ok(coordinate(id));
    };
    auto convert = [](SplineIntervalError error) { return error; };
    return try_range<SplineIntervalError>(infallible, convert);
  }

  // Fallible coordinate lookup; child ranges are evaluated in reference order.
  template <class E, class F, class Convert>
  [[nodiscard]] SplineResult<SplineInterval, E> try_range(F& coordinate, Convert& convert) const {
    using Result = SplineResult<SplineInterval, E>;
    const auto* node = std::get_if<Node>(&data);
    if (node == nullptr) {
      auto exact = SplineInterval::exact(std::get<float>(data));
      if (exact.error) return Result::err(convert(*exact.error));
      return Result::ok(*exact.value);
    }

    auto input_result = coordinate((*node)->coordinate);
    if (input_result.error) return Result::err(*input_result.error);
    const SplineInterval input = *input_result.value;
    if (input.is_nai()) return Result::ok(input);

    float minimum = std::numeric_limits<float>::infinity();
    float maximum = -std::numeric_limits<float>::infinity();
    const auto extend = [](const SplinePoint<C>& point, float at, float value) {
      return point.derivative == 0.0f ? value : value + point.derivative * (at - point.location);
    };

    const auto& first = (*node)->points.front();
    const auto& last = (*node)->points.back();
    if (input.min() < first.location) {
      auto value = first.value.template try_range<E>(coordinate, convert);
      if (value.error) return Result::err(*value.error);
      const float low = extend(first, input.min(), value.value->min());
      const float high = extend(first, input.min(), value.value->max());
      minimum = detail::java_min(minimum, detail::java_min(low, high));
      maximum = detail::java_max(maximum, detail::java_max(low, high));
    }
    if (input.max() > last.location) {
      auto value = last.value.template try_range<E>(coordinate, convert);
      if (value.error) return Result::err(*value.error);
      const float low = extend(last, input.max(), value.value->min());
      const float high = extend(last, input.max(), value.value->max());
      minimum = detail::java_min(minimum, detail::java_min(low, high));
      maximum = detail::java_max(maximum, detail::java_max(low, high));
    }

    std::vector<SplineInterval> ranges;
    ranges.reserve((*node)->points.size());
    for (const auto& point : (*node)->points) {
      auto value = point.value.template try_range<E>(coordinate, convert);
      if (value.error) return Result::err(*value.error);
      ranges.push_back(*value.value);
    }
    for (const auto& range : ranges) {
      minimum = detail::java_min(minimum, range.min());
      maximum = detail::java_max(maximum, range.max());
    }

    for (std::size_t i = 0; i + 1 < (*node)->points.size(); ++i) {
      const auto& left = (*node)->points[i];
      const auto& right = (*node)->points[i + 1];
      const float width = right.location - left.location;
      const SplineInterval left_range = ranges[i];
      const SplineInterval right_range = ranges[i + 1];
      if (left.derivative == 0.0f && right.derivative == 0.0f) continue;
      const float tangent_left = left.derivative * width;
      const float tangent_right = right.derivative * width;
      const float value_min = detail::java_min(left_range.min(), right_range.min());
      const float value_max = detail::java_max(left_range.max(), right_range.max());
      const float low_left = tangent_left - right_range.max() + left_range.min();
      const float high_left = tangent_left - right_range.min() + left_range.max();
      const float low_right = -tangent_right + right_range.min() - left_range.max();
      const float high_right = -tangent_right + right_range.max() - left_range.min();
      minimum = detail::java_min(minimum, value_min + 0.25f * detail::java_min(low_left, low_right));
      maximum = detail::java_max(maximum, value_max + 0.25f * detail::java_max(high_left, high_right));
    }

    auto result = SplineInterval::create(minimum, maximum);
    if (result.error) return Result::err(convert(*result.error));
    return Result::ok(*result.value);
  }

  [[nodiscard]] std::vector<C*> coordinates_mut() {
    const auto* shared = std::get_if<Node>(&data);
    if (shared == nullptr) return {};
    Node node = *shared;
    // Arc::make_mut: clone before handing out mutable coordinate references.
    if (node.use_count() > 1) {
      node = std::make_shared<MultipointSpline<C>>(*node);
      data = node;
    }
    std::vector<C*> coordinates;
    coordinates.push_back(&node->coordinate);
    for (auto& point : node->points) {
      auto children = point.value.coordinates_mut();
      coordinates.insert(coordinates.end(), children.begin(), children.end());
    }
    return coordinates;
  }

  template <class D, class E, class F>
  [[nodiscard]] SplineResult<CubicSpline<D>, E> try_map_coordinates(F& map) const {
    using Result = SplineResult<CubicSpline<D>, E>;
    const auto* node = std::get_if<Node>(&data);
    if (node == nullptr) return Result::ok(CubicSpline<D>::constant(std::get<float>(data)));

    auto coordinate = map((*node)->coordinate);
    if (coordinate.error) return Result::err(*coordinate.error);
    std::vector<SplinePoint<D>> points;
    points.reserve((*node)->points.size());
    for (const auto& point : (*node)->points) {
      auto value = point.value.template try_map_coordinates<D, E>(map);
      if (value.error) return Result::err(*value.error);
      points.emplace_back(point.location, *value.value, point.derivative);
    }
    // Depth is carried over without revalidation, as in the Rust mapping.
    return Result::ok(CubicSpline<D>::from_node(
        std::make_shared<MultipointSpline<D>>(*coordinate.value, std::move(points), (*node)->depth)));
  }
};

namespace detail {

inline SplineResult<CubicSpline<>, SplineError> compile_spline(
    const CubicSpline<>& spline, const std::vector<std::shared_ptr<SplineDensitySampler>>& inputs,
    std::unordered_map<std::size_t, std::size_t>& ids,
    std::vector<std::shared_ptr<SplineDensitySampler>>& coordinates) {
  using Result = SplineResult<CubicSpline<>, SplineError>;
  const auto* node = std::get_if<CubicSpline<>::Node>(&spline.data);
  if (node == nullptr) return Result::ok(CubicSpline<>::constant(std::get<float>(spline.data)));

  std::size_t coordinate = 0;
  const auto found = ids.find((*node)->coordinate);
  if (found != ids.end()) {
    coordinate = found->second;
  } else {
    if ((*node)->coordinate >= inputs.size()) return Result::err(SplineError::MissingCoordinate);
    coordinate = coordinates.size();
    coordinates.push_back(inputs[(*node)->coordinate]);
    ids.emplace((*node)->coordinate, coordinate);
  }

  std::vector<SplinePoint<>> points;
  points.reserve((*node)->points.size());
  for (const auto& point : (*node)->points) {
    auto value = compile_spline(point.value, inputs, ids, coordinates);
    if (value.error) return Result::err(*value.error);
    points.emplace_back(point.location, *value.value, point.derivative);
  }
  return CubicSpline<>::multipoint(coordinate, std::move(points));
}

}  // namespace detail

class SplineSampler final : public SplineDensitySampler {
 public:
  static SplineResult<SplineSampler, SplineError> create(
      const CubicSpline<>& spline, const std::vector<std::shared_ptr<SplineDensitySampler>>& inputs) {
    if (const auto* value = std::get_if<float>(&spline.data); value != nullptr && std::isnan(*value))
      return SplineResult<SplineSampler, SplineError>::err(SplineError::NanConstant);
    std::unordered_map<std::size_t, std::size_t> ids;
    std::vector<std::shared_ptr<SplineDensitySampler>> coordinates;
    auto compiled = detail::compile_spline(spline, inputs, ids, coordinates);
    if (compiled.error) return SplineResult<SplineSampler, SplineError>::err(*compiled.error);
    return SplineResult<SplineSampler, SplineError>::ok(
        SplineSampler(*compiled.value, std::move(coordinates)));
  }

  [[nodiscard]] std::size_t coordinate_count() const { return coordinates_.size(); }

  [[nodiscard]] std::optional<SplineInputRefs> pointwise_inputs() const override {
    SplineInputRefs inputs;
    inputs.reserve(coordinates_.size());
    for (const auto& input : coordinates_) inputs.push_back(&input);
    return inputs;
  }

  [[nodiscard]] SplineResult<float, SplineSampleError> sample_value(
      SplineContext& context, std::array<std::int32_t, 3> position) const override {
    return context.with_buffer<float, SplineSampleError>(
        coordinates_.size(), [&](SplineContext& inner, std::vector<float>& values) {
          std::fill(values.begin(), values.end(), std::numeric_limits<float>::quiet_NaN());
          auto coordinate = [&](std::size_t id) -> SplineResult<float, SplineSampleError> {
            // NaN results are retried, matching the scalar cache behavior.
            if (std::isnan(values[id])) {
              auto value = coordinates_[id]->sample_value(inner, position);
              if (value.error) return SplineResult<float, SplineSampleError>::err(*value.error);
              values[id] = *value.value;
            }
            return SplineResult<float, SplineSampleError>::ok(values[id]);
          };
          return spline_.sample<SplineSampleError>(coordinate);
        });
  }

  [[nodiscard]] std::optional<SplineSampleError> sample_volume(
      SplineContext& context, std::vector<float>& buffer, SplineVolume volume) const override {
    if (buffer.size() < volume.size()) return SplineSampleError::BufferTooShort;
    if (const auto* constant = std::get_if<float>(&spline_.data)) {
      std::fill(buffer.begin(), buffer.end(), *constant);
      return std::nullopt;
    }
    if (buffer.size() != volume.size()) return SplineSampleError::ExactBufferSizeRequired;

    std::vector<std::optional<std::vector<float>>> buffers(coordinates_.size());
    std::optional<SplineSampleError> failure;
    for (std::size_t index = 0; index < volume.size(); ++index) {
      auto coordinate = [&](std::size_t id) -> SplineResult<float, SplineSampleError> {
        if (!buffers[id]) {
          std::vector<float> scratch;
          if (!context.scratch.empty()) {
            scratch = std::move(context.scratch.back());
            context.scratch.pop_back();
          }
          scratch.resize(volume.size(), 0.0f);
          if (auto error = coordinates_[id]->sample_volume(context, scratch, volume)) {
            context.scratch.push_back(std::move(scratch));
            return SplineResult<float, SplineSampleError>::err(*error);
          }
          buffers[id] = std::move(scratch);
        }
        return SplineResult<float, SplineSampleError>::ok((*buffers[id])[index]);
      };
      auto value = spline_.sample<SplineSampleError>(coordinate);
      if (value.error) {
        failure = *value.error;
        break;
      }
      buffer[index] = *value.value;
    }
    // Release in coordinate-ID order, even when a later lazy child failed.
    for (auto& owned : buffers) {
      if (owned) context.scratch.push_back(std::move(*owned));
    }
    return failure;
  }

 private:
  SplineSampler(CubicSpline<> spline, std::vector<std::shared_ptr<SplineDensitySampler>> coordinates)
      : spline_(std::move(spline)), coordinates_(std::move(coordinates)) {}

  CubicSpline<> spline_;
  std::vector<std::shared_ptr<SplineDensitySampler>> coordinates_;
};

}  // namespace facile::core
