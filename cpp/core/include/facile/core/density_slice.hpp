#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core {

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

// Slice-only subset of Rust's SampleError: the variants this port can produce
// are SampleError::Volume(DensityError) and its BufferTooShort conversion.
struct SampleError {
  DensityError density;
  explicit SampleError(DensityError value) : density(value) {}
  friend bool operator==(const SampleError&, const SampleError&) = default;
};

template <class T>
struct DensityResult {
  std::optional<T> value;
  std::optional<SampleError> error;
  [[nodiscard]] bool ok() const { return !error.has_value(); }
};

// Bounded strided volume, flat layout Z, X, Y (Y innermost).
class DensityVolume {
 public:
  using Sizes = std::array<std::size_t, 3>;
  using Coordinates = std::array<std::int32_t, 3>;

  static DensityResult<DensityVolume> create(Coordinates sizes, Coordinates minimum, Coordinates steps) {
    for (auto size : sizes) {
      if (size <= 0) return {std::nullopt, SampleError(DensityError::NonpositiveDimensions)};
    }
    for (auto step : steps) {
      if (step <= 0) return {std::nullopt, SampleError(DensityError::NonpositiveSteps)};
    }
    std::size_t total = 1;
    const auto limit = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    for (auto size : sizes) {
      const auto value = static_cast<std::size_t>(size);
      if (total > limit / value) return {std::nullopt, SampleError(DensityError::VolumeTooLarge)};
      total *= value;
    }
    DensityVolume volume;
    volume.sizes_ = {static_cast<std::size_t>(sizes[0]), static_cast<std::size_t>(sizes[1]),
                     static_cast<std::size_t>(sizes[2])};
    volume.minimum_ = minimum;
    volume.steps_ = steps;
    volume.size_ = total;
    return {volume, std::nullopt};
  }

  [[nodiscard]] Sizes sizes() const { return sizes_; }
  [[nodiscard]] Coordinates minimum() const { return minimum_; }
  [[nodiscard]] Coordinates steps() const { return steps_; }
  [[nodiscard]] std::size_t size() const { return size_; }

  // Rust uses wrapping_add / wrapping_mul on i32 coordinates.
  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const {
    const auto left = static_cast<std::uint32_t>(minimum_[axis]);
    const auto right = static_cast<std::uint32_t>(static_cast<std::uint32_t>(index) *
                                                  static_cast<std::uint32_t>(steps_[axis]));
    const auto wrapped = left + right;
    constexpr auto sign_bit = static_cast<std::uint32_t>(1U << 31);
    if ((wrapped & sign_bit) == 0) return static_cast<std::int32_t>(wrapped);
    return static_cast<std::int32_t>(static_cast<std::int64_t>(wrapped) - 0x1'0000'0000LL);
  }

  friend bool operator==(const DensityVolume&, const DensityVolume&) = default;

 private:
  Sizes sizes_{1, 1, 1};
  Coordinates minimum_{0, 0, 0};
  Coordinates steps_{1, 1, 1};
  std::size_t size_ = 1;
};

inline std::optional<SampleError> check_buffer(const std::vector<float>& buffer, const DensityVolume& volume) {
  if (buffer.size() < volume.size()) return SampleError(DensityError::BufferTooShort);
  return std::nullopt;
}

class DensitySampler;
using DensitySamplerPtr = std::shared_ptr<const DensitySampler>;
using DensitySamplerInputRef = std::reference_wrapper<const DensitySamplerPtr>;

// PlaneKey mirrors Rust's (usize, [i32; 3], [usize; 2], [i32; 2]) key; the
// pointer is only an identity token, never an owning or dereferenced pointer.
struct PlaneKey {
  const void* sampler = nullptr;
  std::array<std::int32_t, 3> minimum{};
  std::array<std::size_t, 2> sizes{};
  std::array<std::int32_t, 2> steps{};
  friend bool operator==(const PlaneKey&, const PlaneKey&) = default;
};

struct PlaneKeyHash {
  std::size_t operator()(const PlaneKey& key) const noexcept {
    std::size_t hash = std::hash<const void*>{}(key.sampler);
    const auto mix = [&hash](std::size_t value) {
      hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
    };
    for (auto value : key.minimum) mix(static_cast<std::size_t>(value));
    for (auto value : key.sizes) mix(value);
    for (auto value : key.steps) mix(static_cast<std::size_t>(value));
    return hash;
  }
};

class SamplerContext {
 public:
  using PlaneMap = std::unordered_map<PlaneKey, std::vector<float>, PlaneKeyHash>;

  SamplerContext() = default;
  static SamplerContext with_planes() {
    SamplerContext context;
    context.enable_planes();
    return context;
  }

  void enable_planes() { planes_.emplace(); }
  [[nodiscard]] bool planes_enabled() const noexcept { return planes_.has_value(); }
  [[nodiscard]] PlaneMap* planes() noexcept { return planes_ ? &*planes_ : nullptr; }
  [[nodiscard]] const PlaneMap* planes() const noexcept { return planes_ ? &*planes_ : nullptr; }
  void clear_planes() {
    if (planes_) planes_->clear();
  }

  // Worker-owned scratch reuse; the callback sees the same context.
  template <class F>
  std::optional<SampleError> with_buffer(std::size_t size, F&& callback) {
    std::vector<float> buffer;
    if (!scratch_.empty()) {
      buffer = std::move(scratch_.back());
      scratch_.pop_back();
    }
    buffer.resize(size, 0.0f);
    auto error = std::forward<F>(callback)(*this, buffer);
    scratch_.push_back(std::move(buffer));
    return error;
  }

 private:
  std::vector<std::vector<float>> scratch_;
  std::optional<PlaneMap> planes_;
};

class DensitySampler {
 public:
  virtual ~DensitySampler() = default;

  virtual DensityResult<float> sample_value(SamplerContext&, std::array<std::int32_t, 3> position) const = 0;

  virtual std::optional<SampleError> sample_volume(SamplerContext& context, std::vector<float>& buffer,
                                                   const DensityVolume& volume) const {
    if (auto error = check_buffer(buffer, volume)) return error;
    const auto sizes = volume.sizes();
    std::size_t index = 0;
    for (std::size_t z = 0; z < sizes[2]; ++z) {
      const auto bz = volume.coordinate(2, z);
      for (std::size_t x = 0; x < sizes[0]; ++x) {
        const auto bx = volume.coordinate(0, x);
        for (std::size_t y = 0; y < sizes[1]; ++y) {
          auto result = sample_value(context, {bx, volume.coordinate(1, y), bz});
          if (result.error) return result.error;
          buffer[index++] = result.value.value_or(0.0f);
        }
      }
    }
    return std::nullopt;
  }

  // Some(...) in Rust: every output depends only on its own position and inputs.
  [[nodiscard]] virtual std::vector<DensitySamplerInputRef> pointwise_inputs() const { return {}; }
};

struct SliceAxes {
  struct X {
    std::int32_t value;
    friend bool operator==(const X&, const X&) = default;
  };
  struct Y {
    std::int32_t value;
    friend bool operator==(const Y&, const Y&) = default;
  };
  struct Z {
    std::int32_t value;
    friend bool operator==(const Z&, const Z&) = default;
  };
  struct Xz {
    std::int32_t x;
    std::int32_t z;
    friend bool operator==(const Xz&, const Xz&) = default;
  };

  std::variant<X, Y, Z, Xz> axis;

  [[nodiscard]] std::array<std::optional<std::int32_t>, 3> coordinates() const noexcept {
    if (const auto* value = std::get_if<X>(&axis)) return {value->value, std::nullopt, std::nullopt};
    if (const auto* value = std::get_if<Y>(&axis)) return {std::nullopt, value->value, std::nullopt};
    if (const auto* value = std::get_if<Z>(&axis)) return {std::nullopt, std::nullopt, value->value};
    const auto& value = std::get<Xz>(axis);
    return {value.x, std::nullopt, value.z};
  }

  friend bool operator==(const SliceAxes&, const SliceAxes&) = default;
};

namespace detail {

inline void spread(const std::array<std::optional<std::int32_t>, 3>& fixed, const DensityVolume& volume,
                   const DensityVolume& reduced, const std::vector<float>& samples, std::vector<float>& buffer) {
  const auto sizes = volume.sizes();
  const auto reduced_sizes = reduced.sizes();
  const auto sx = sizes[0];
  const auto sy = sizes[1];
  const auto sz = sizes[2];
  const auto rx = reduced_sizes[0];
  const auto ry = reduced_sizes[1];
  for (std::size_t z = 0; z < sz; ++z) {
    const auto source_z = fixed[2].has_value() ? 0 : z;
    for (std::size_t x = 0; x < sx; ++x) {
      const auto source_x = fixed[0].has_value() ? 0 : x;
      const auto source = (source_x + source_z * rx) * ry;
      const auto target = (x + z * sx) * sy;
      if (fixed[1].has_value()) {
        std::fill(buffer.begin() + static_cast<std::ptrdiff_t>(target),
                  buffer.begin() + static_cast<std::ptrdiff_t>(target + sy), samples[source]);
      } else {
        std::copy_n(samples.begin() + static_cast<std::ptrdiff_t>(source), static_cast<std::ptrdiff_t>(sy),
                    buffer.begin() + static_cast<std::ptrdiff_t>(target));
      }
    }
  }
}

}  // namespace detail

struct SliceSampler final : DensitySampler {
  DensitySamplerPtr input;
  SliceAxes axes;

  SliceSampler(DensitySamplerPtr sampler, SliceAxes slice_axes)
      : input(std::move(sampler)), axes(slice_axes) {
    if (!input) throw std::invalid_argument("SliceSampler requires an input sampler");
  }

  [[nodiscard]] std::vector<DensitySamplerInputRef> pointwise_inputs() const override {
    return {std::cref(input)};
  }

  DensityResult<float> sample_value(SamplerContext& context, std::array<std::int32_t, 3> position) const override {
    const auto fixed = axes.coordinates();
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (fixed[axis]) position[axis] = *fixed[axis];
    }
    return input->sample_value(context, position);
  }

  std::optional<SampleError> sample_volume(SamplerContext& context, std::vector<float>& buffer,
                                           const DensityVolume& volume) const override {
    if (auto error = check_buffer(buffer, volume)) return error;
    const auto fixed = axes.coordinates();
    auto sizes = volume.sizes();
    auto minimum = volume.minimum();
    const auto steps = volume.steps();
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (fixed[axis]) {
        sizes[axis] = 1;
        minimum[axis] = *fixed[axis];
      }
    }
    auto reduced_result = DensityVolume::create(
        {static_cast<std::int32_t>(sizes[0]), static_cast<std::int32_t>(sizes[1]),
         static_cast<std::int32_t>(sizes[2])},
        minimum, steps);
    if (reduced_result.error) return reduced_result.error;
    const auto& reduced = *reduced_result.value;

    // An unchanged slice delegates so the child's tail and partial writes survive.
    if (reduced == volume) return input->sample_volume(context, buffer, volume);

    std::optional<PlaneKey> plane;
    if (fixed[1].has_value() && context.planes() != nullptr) {
      plane = PlaneKey{this, reduced.minimum(), {reduced.sizes()[0], reduced.sizes()[2]},
                       {steps[0], steps[2]}};
    }
    if (plane && context.planes() != nullptr) {
      const auto found = context.planes()->find(*plane);
      if (found != context.planes()->end()) {
        detail::spread(fixed, volume, reduced, found->second, buffer);
        return std::nullopt;
      }
    }

    return context.with_buffer(reduced.size(), [&](SamplerContext& inner, std::vector<float>& samples) {
      if (auto error = input->sample_volume(inner, samples, reduced)) return error;
      detail::spread(fixed, volume, reduced, samples, buffer);
      if (plane && inner.planes() != nullptr) {
        (*inner.planes())[*plane] =
            std::vector<float>(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(reduced.size()));
      }
      return std::optional<SampleError>{};
    });
  }
};

}  // namespace facile::core
