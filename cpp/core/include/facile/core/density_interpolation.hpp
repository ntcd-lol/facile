#pragma once

// Port of horizon-core/src/density/interpolation.rs (density interpolation over
// a coarse grid). Scalar and bulk evaluation keep Rust's distinct float paths.

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

namespace facile::core {

enum class DensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

struct SampleError {
  enum class Kind {
    Volume,
    ZeroGradientPeriod,
    ExactBufferSizeRequired,
    CacheIdOutOfRange,
    RecursiveCache,
    SurfaceRequiresSingleLayer,
    SurfaceSearchOverflow,
  };

  Kind kind = Kind::Volume;
  DensityError volume = DensityError::NonpositiveDimensions;

  static SampleError from_volume(DensityError error) {
    SampleError result;
    result.kind = Kind::Volume;
    result.volume = error;
    return result;
  }
  static SampleError of(Kind kind) {
    SampleError result;
    result.kind = kind;
    return result;
  }
  friend bool operator==(const SampleError&, const SampleError&) = default;
};

// Rust Result<T, SampleError>, split into the two usual C++ members.
template <class T>
struct DensityResult {
  std::optional<T> value;
  std::optional<SampleError> error;

  static DensityResult ok(T result) {
    DensityResult out;
    out.value = std::move(result);
    return out;
  }
  static DensityResult err(SampleError error) {
    DensityResult out;
    out.error = error;
    return out;
  }
  [[nodiscard]] bool has_value() const { return value.has_value(); }
  [[nodiscard]] explicit operator bool() const { return has_value(); }
  [[nodiscard]] T& operator*() { return *value; }
  [[nodiscard]] const T& operator*() const { return *value; }
  [[nodiscard]] T* operator->() { return &*value; }
  [[nodiscard]] const T* operator->() const { return &*value; }
};

template <>
struct DensityResult<void> {
  std::optional<SampleError> error;

  static DensityResult ok() { return {}; }
  static DensityResult err(SampleError error) {
    DensityResult out;
    out.error = error;
    return out;
  }
  [[nodiscard]] bool has_value() const { return !error.has_value(); }
  [[nodiscard]] explicit operator bool() const { return has_value(); }
};

template <class T>
DensityResult<void> discard_value(DensityResult<T> result) {
  if (!result) return DensityResult<void>::err(*result.error);
  return DensityResult<void>::ok();
}

namespace detail {

inline std::int32_t wrapping_add(std::int32_t a, std::int32_t b) {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
inline std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
inline std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}
inline std::int32_t wrapping_neg(std::int32_t value) {
  return std::bit_cast<std::int32_t>(0u - static_cast<std::uint32_t>(value));
}
inline std::int32_t div_euclid(std::int32_t a, std::int32_t b) {
  const std::int64_t quotient = static_cast<std::int64_t>(a) / static_cast<std::int64_t>(b);
  const std::int64_t remainder = static_cast<std::int64_t>(a) % static_cast<std::int64_t>(b);
  const std::int64_t q = quotient + ((remainder != 0 && ((remainder < 0) != (b < 0))) ? -1 : 0);
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(q)));
}
inline std::int32_t rem_euclid(std::int32_t a, std::int32_t b) {
  std::int64_t remainder = static_cast<std::int64_t>(a) % static_cast<std::int64_t>(b);
  if (remainder < 0) remainder += static_cast<std::int64_t>(b) < 0 ? -static_cast<std::int64_t>(b)
                                                                  : static_cast<std::int64_t>(b);
  return static_cast<std::int32_t>(remainder);
}
inline float lerp(float alpha, float first, float second) {
  return first + alpha * (second - first);
}

} // namespace detail

// Bounded strided density volume; flat layout Z, X, Y (Y innermost). Coordinates
// keep Java's i32 wrapping, as in the Rust Volume type.
class DensityVolume {
public:
  static DensityResult<DensityVolume> make(std::array<std::int32_t, 3> sizes,
                                           std::array<std::int32_t, 3> minimum,
                                           std::array<std::int32_t, 3> steps) {
    std::array<std::size_t, 3> converted{};
    for (std::size_t i = 0; i < 3; ++i) {
      if (sizes[i] <= 0)
        return DensityResult<DensityVolume>::err(SampleError::from_volume(DensityError::NonpositiveDimensions));
      converted[i] = static_cast<std::size_t>(sizes[i]);
    }
    for (std::size_t i = 0; i < 3; ++i) {
      if (steps[i] <= 0)
        return DensityResult<DensityVolume>::err(SampleError::from_volume(DensityError::NonpositiveSteps));
    }
    std::size_t size = 1;
    for (std::size_t i = 0; i < 3; ++i) {
      if (converted[i] != 0 && size > std::numeric_limits<std::size_t>::max() / converted[i])
        return DensityResult<DensityVolume>::err(SampleError::from_volume(DensityError::VolumeTooLarge));
      size *= converted[i];
      if (size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
        return DensityResult<DensityVolume>::err(SampleError::from_volume(DensityError::VolumeTooLarge));
    }
    DensityVolume out;
    out.sizes_ = converted;
    out.minimum_ = minimum;
    out.steps_ = steps;
    out.size_ = size;
    return DensityResult<DensityVolume>::ok(out);
  }

  [[nodiscard]] std::array<std::size_t, 3> sizes() const { return sizes_; }
  [[nodiscard]] std::array<std::int32_t, 3> minimum() const { return minimum_; }
  [[nodiscard]] std::array<std::int32_t, 3> steps() const { return steps_; }
  [[nodiscard]] std::size_t size() const { return size_; }

  [[nodiscard]] std::array<std::int32_t, 3> maximum() const {
    std::array<std::int32_t, 3> result{};
    for (std::size_t i = 0; i < 3; ++i) result[i] = detail::wrapping_sub(coordinate(i, sizes_[i]), 1);
    return result;
  }
  [[nodiscard]] std::optional<std::size_t> index(std::array<std::size_t, 3> position) const {
    for (std::size_t i = 0; i < 3; ++i) {
      if (position[i] >= sizes_[i]) return std::nullopt;
    }
    return position[1] + (position[0] + position[2] * sizes_[0]) * sizes_[1];
  }
  [[nodiscard]] std::optional<std::int32_t> block(std::size_t axis, std::size_t index) const {
    if (axis >= 3 || index >= sizes_[axis]) return std::nullopt;
    return coordinate(axis, index);
  }
  [[nodiscard]] std::optional<std::size_t> index_of_block(std::array<std::int32_t, 3> position) const {
    std::array<std::size_t, 3> at{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const std::int32_t relative = detail::wrapping_sub(position[axis], minimum_[axis]);
      const std::int32_t extent = detail::wrapping_mul(static_cast<std::int32_t>(sizes_[axis]), steps_[axis]);
      if (relative < 0 || relative >= extent || relative % steps_[axis] != 0) return std::nullopt;
      at[axis] = static_cast<std::size_t>(relative / steps_[axis]);
    }
    return index(at);
  }
  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const {
    return detail::wrapping_add(
        minimum_[axis],
        detail::wrapping_mul(static_cast<std::int32_t>(index), steps_[axis]));
  }
  friend bool operator==(const DensityVolume&, const DensityVolume&) = default;

private:
  std::array<std::size_t, 3> sizes_{};
  std::array<std::int32_t, 3> minimum_{};
  std::array<std::int32_t, 3> steps_{};
  std::size_t size_ = 0;
};

inline DensityResult<void> check_buffer(std::span<const float> buffer, DensityVolume volume) {
  if (buffer.size() < volume.size())
    return DensityResult<void>::err(SampleError::from_volume(DensityError::BufferTooShort));
  return DensityResult<void>::ok();
}

// An interpolated sampler's input values over a volume on its cell lattice.
struct LatticeSamples {
  using Key = std::pair<std::uint64_t, std::size_t>;
  Key sampler{};
  DensityVolume volume{};
  std::vector<float> values;
};

class InterpolatedSampler;

// Worker-owned scratch storage and lattice reuse/capture state.
class SamplerContext {
public:
  template <class F>
  auto with_buffer(std::size_t size, F&& sample)
      -> decltype(sample(std::declval<SamplerContext&>(), std::declval<std::span<float>&>())) {
    std::vector<float> buffer;
    if (!scratch_.empty()) {
      buffer = std::move(scratch_.back());
      scratch_.pop_back();
    }
    buffer.resize(size, 0.0f);
    auto result = sample(*this, std::span<float>(buffer.data(), buffer.size()));
    scratch_.push_back(std::move(buffer));
    return result;
  }

  void reset() {
    capture_.reset();
    lattice_.clear();
  }
  void capture_lattice() { capture_ = std::vector<LatticeSamples>{}; }
  [[nodiscard]] std::vector<LatticeSamples> take_lattice_capture() {
    if (!capture_) return {};
    std::vector<LatticeSamples> result = std::move(*capture_);
    capture_.reset();
    return result;
  }
  void set_lattice(std::vector<LatticeSamples> lattice) { lattice_ = std::move(lattice); }
  void clear_lattice() { lattice_.clear(); }
  void clear_scratch() { scratch_.clear(); }
  [[nodiscard]] bool sparse() const { return sparse_; }
  void set_sparse(bool sparse) { sparse_ = sparse; }

private:
  std::vector<std::vector<float>> scratch_;
  bool sparse_ = false;
  std::optional<std::vector<LatticeSamples>> capture_;
  std::vector<LatticeSamples> lattice_;
  friend class InterpolatedSampler;
};

// Index then block position, Z, X, Y innermost, as in the Rust visit helper.
template <class F>
DensityResult<void> visit(DensityVolume volume, F&& cell) {
  const auto [sx, sy, sz] = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sz; ++z) {
    const std::int32_t bz = volume.coordinate(2, z);
    for (std::size_t x = 0; x < sx; ++x) {
      const std::int32_t bx = volume.coordinate(0, x);
      for (std::size_t y = 0; y < sy; ++y) {
        auto result = cell(index, std::array<std::int32_t, 3>{bx, volume.coordinate(1, y), bz});
        if (!result) return discard_value(std::move(result));
        ++index;
      }
    }
  }
  return DensityResult<void>::ok();
}

class DensitySampler {
public:
  virtual ~DensitySampler() = default;
  virtual DensityResult<float> sample_value(SamplerContext& context,
                                            std::array<std::int32_t, 3> position) const = 0;
  virtual DensityResult<void> sample_volume(SamplerContext& context, std::span<float> buffer,
                                            DensityVolume volume) const {
    auto checked = check_buffer(buffer, volume);
    if (!checked) return checked;
    return visit(volume, [&](std::size_t index, std::array<std::int32_t, 3> position) -> DensityResult<void> {
      auto value = sample_value(context, position);
      if (!value) return DensityResult<void>::err(*value.error);
      buffer[index] = *value;
      return DensityResult<void>::ok();
    });
  }
  // Engaged optional: pointwise, containing its pointwise inputs. nullopt: unknown.
  virtual std::optional<std::vector<std::shared_ptr<const DensitySampler>>> pointwise_inputs() const {
    return std::nullopt;
  }
};

inline bool is_pointwise(const std::shared_ptr<const DensitySampler>& root) {
  if (!root) return false;
  std::unordered_set<const DensitySampler*> seen;
  std::vector<std::shared_ptr<const DensitySampler>> stack{root};
  while (!stack.empty()) {
    auto sampler = stack.back();
    stack.pop_back();
    if (!seen.insert(sampler.get()).second) continue;
    auto inputs = sampler->pointwise_inputs();
    if (!inputs) return false;
    for (const auto& input : *inputs) stack.push_back(input);
  }
  return true;
}

class InterpolatedSampler final : public DensitySampler {
public:
  // Rust's `new` (a C++ keyword); cell size is [xz, y, xz].
  static DensityResult<InterpolatedSampler> make(std::shared_ptr<const DensitySampler> input,
                                                 std::int32_t cell_size_xz,
                                                 std::int32_t cell_size_y) {
    if (cell_size_xz <= 0 || cell_size_y <= 0) {
      return DensityResult<InterpolatedSampler>::err(
          SampleError::from_volume(DensityError::NonpositiveSteps));
    }
    const bool pointwise = is_pointwise(input);
    std::array<std::int32_t, 3> cell{cell_size_xz, cell_size_y, cell_size_xz};
    std::array<float, 3> inverse{};
    for (std::size_t i = 0; i < 3; ++i) inverse[i] = 1.0f / static_cast<float>(cell[i]);
    return DensityResult<InterpolatedSampler>::ok(
        InterpolatedSampler(std::move(input), cell, inverse, pointwise, std::nullopt));
  }

  [[nodiscard]] InterpolatedSampler with_identity(std::uint64_t compiler, std::size_t function) const {
    auto copy = *this;
    copy.identity_ = LatticeSamples::Key{compiler, function};
    return copy;
  }
  [[nodiscard]] std::array<std::int32_t, 3> cell_size() const { return cell_size_; }
  [[nodiscard]] bool pointwise_input() const { return pointwise_input_; }

  DensityResult<float> sample_value(SamplerContext& context,
                                    std::array<std::int32_t, 3> position) const override {
    std::array<std::int32_t, 3> remainder{};
    for (std::size_t i = 0; i < 3; ++i) remainder[i] = detail::rem_euclid(position[i], cell_size_[i]);
    if (remainder == std::array<std::int32_t, 3>{0, 0, 0}) return input_->sample_value(context, position);

    std::array<std::int32_t, 3> minimum{};
    for (std::size_t i = 0; i < 3; ++i) minimum[i] = detail::wrapping_sub(position[i], remainder[i]);
    auto volume_result = DensityVolume::make({2, 2, 2}, minimum, cell_size_);
    if (!volume_result) return DensityResult<float>::err(*volume_result.error);
    const DensityVolume volume = *volume_result;
    return context.with_buffer(8, [&](SamplerContext& ctx, std::span<float> corners) -> DensityResult<float> {
      auto sampled = input_->sample_volume(ctx, corners, volume);
      if (!sampled) return DensityResult<float>::err(*sampled.error);
      // Scalar queries divide; bulk queries multiply by the precomputed inverse.
      std::array<float, 3> alpha{};
      for (std::size_t i = 0; i < 3; ++i)
        alpha[i] = static_cast<float>(remainder[i]) / static_cast<float>(cell_size_[i]);
      const float xy0 = detail::lerp(alpha[1], detail::lerp(alpha[0], corners[0], corners[2]),
                                     detail::lerp(alpha[0], corners[1], corners[3]));
      const float xy1 = detail::lerp(alpha[1], detail::lerp(alpha[0], corners[4], corners[6]),
                                     detail::lerp(alpha[0], corners[5], corners[7]));
      return DensityResult<float>::ok(detail::lerp(alpha[2], xy0, xy1));
    });
  }

  DensityResult<void> sample_volume(SamplerContext& context, std::span<float> output,
                                    DensityVolume volume) const override {
    auto checked = check_buffer(output, volume);
    if (!checked) return checked;

    if (context.sparse()) {
      bool aligned = true;
      for (std::size_t i = 0; i < 3; ++i) {
        if (volume.steps()[i] % cell_size_[i] != 0 ||
            detail::rem_euclid(volume.minimum()[i], cell_size_[i]) != 0)
          aligned = false;
      }
      if (aligned) return input_->sample_volume(context, output, volume);
      return visit(volume, [&](std::size_t index, std::array<std::int32_t, 3> position) -> DensityResult<void> {
        auto value = sample_value(context, position);
        if (!value) return DensityResult<void>::err(*value.error);
        output[index] = *value;
        return DensityResult<void>::ok();
      });
    }

    bool aligned = true;
    for (std::size_t i = 0; i < 3; ++i) {
      if (!((volume.steps()[i] == cell_size_[i] || volume.sizes()[i] == 1) &&
            detail::rem_euclid(volume.minimum()[i], cell_size_[i]) == 0))
        aligned = false;
    }
    if (aligned) {
      auto sampled = input_->sample_volume(context, output, volume);
      if (!sampled) return sampled;
      if (pointwise_input_ && volume.steps() == cell_size_ && identity_ && context.capture_) {
        const bool known = std::any_of(
            context.capture_->begin(), context.capture_->end(), [&](const LatticeSamples& piece) {
              return piece.sampler == *identity_ && piece.volume == volume;
            });
        if (!known) {
          std::vector<float> values(output.begin(),
                                    output.begin() + static_cast<std::ptrdiff_t>(volume.size()));
          context.capture_->push_back(LatticeSamples{*identity_, volume, std::move(values)});
        }
      }
      return DensityResult<void>::ok();
    }

    if (volume.steps() == std::array<std::int32_t, 3>{1, 1, 1}) {
      return sample_block_volume(context, output, volume);
    }

    // Vanilla evaluates the whole block-resolution bounding volume, then picks
    // strided samples from it, including trailing unsampled blocks.
    std::array<std::int32_t, 3> dense_sizes{};
    for (std::size_t i = 0; i < 3; ++i)
      dense_sizes[i] = detail::wrapping_mul(static_cast<std::int32_t>(volume.sizes()[i]),
                                            volume.steps()[i]);
    auto dense_result = DensityVolume::make(dense_sizes, volume.minimum(), {1, 1, 1});
    if (!dense_result) return DensityResult<void>::err(*dense_result.error);
    const DensityVolume dense = *dense_result;
    return context.with_buffer(dense.size(), [&](SamplerContext& ctx, std::span<float> samples) -> DensityResult<void> {
      auto filled = sample_block_volume(ctx, samples, dense);
      if (!filled) return filled;
      const auto [sx, sy, sz] = volume.sizes();
      const auto steps = volume.steps();
      for (std::size_t z = 0; z < sz; ++z) {
        for (std::size_t x = 0; x < sx; ++x) {
          for (std::size_t y = 0; y < sy; ++y) {
            const std::array<std::size_t, 3> at{
                x * static_cast<std::size_t>(steps[0]),
                y * static_cast<std::size_t>(steps[1]),
                z * static_cast<std::size_t>(steps[2])};
            const auto source = dense.index(at);
            if (!source)
              return DensityResult<void>::err(
                  SampleError::from_volume(DensityError::VolumeTooLarge));
            output[(x + z * sx) * sy + y] = samples[*source];
          }
        }
      }
      return DensityResult<void>::ok();
    });
  }

private:
  InterpolatedSampler(std::shared_ptr<const DensitySampler> input,
                      std::array<std::int32_t, 3> cell_size,
                      std::array<float, 3> inverse, bool pointwise_input,
                      std::optional<LatticeSamples::Key> identity)
      : input_(std::move(input)), cell_size_(cell_size), inverse_(inverse),
        pointwise_input_(pointwise_input), identity_(identity) {}

  DensityResult<void> sample_block_volume(SamplerContext& context, std::span<float> output,
                                          DensityVolume volume) const {
    const auto minimum = volume.minimum();
    const auto maximum = volume.maximum();
    std::array<std::int32_t, 3> first{};
    std::array<std::int32_t, 3> counts{};
    std::array<std::int32_t, 3> coarse_sizes{};
    for (std::size_t i = 0; i < 3; ++i) {
      first[i] = detail::div_euclid(minimum[i], cell_size_[i]);
      counts[i] = detail::wrapping_add(
          detail::wrapping_sub(detail::div_euclid(maximum[i], cell_size_[i]), first[i]), 1);
      coarse_sizes[i] = detail::wrapping_add(
          counts[i], detail::rem_euclid(maximum[i], cell_size_[i]) != 0 ? 1 : 0);
    }
    std::array<std::int32_t, 3> coarse_minimum{};
    for (std::size_t i = 0; i < 3; ++i)
      coarse_minimum[i] = detail::wrapping_mul(first[i], cell_size_[i]);
    auto coarse_result = DensityVolume::make(coarse_sizes, coarse_minimum, cell_size_);
    if (!coarse_result) return DensityResult<void>::err(*coarse_result.error);
    const DensityVolume coarse = *coarse_result;

    return context.with_buffer(coarse.size(), [&](SamplerContext& ctx, std::span<float> buffer) -> DensityResult<void> {
      auto reused = samples_from_lattice(ctx, buffer, coarse);
      if (!reused) return DensityResult<void>::err(*reused.error);
      if (!*reused) {
        auto sampled = input_->sample_volume(ctx, buffer, coarse);
        if (!sampled) return sampled;
      }
      if (fill_whole_cells(output, volume, coarse, buffer)) return DensityResult<void>::ok();

      const auto [size_x, size_y, size_z] = coarse.sizes();
      std::array<std::size_t, 3> count{};
      for (std::size_t i = 0; i < 3; ++i)
        count[i] = counts[i] > 0 ? static_cast<std::size_t>(counts[i]) : 0;
      // Corner samples past the coarse grid clamp to its last layer.
      const auto next = [](std::size_t i, std::size_t size) { return std::min(i + 1, size - 1); };
      for (std::size_t z = 0; z < count[2]; ++z) {
        const std::array<std::size_t, 2> zs{z, next(z, size_z)};
        for (std::size_t x = 0; x < count[0]; ++x) {
          const std::array<std::size_t, 2> xs{x, next(x, size_x)};
          // Corner bit 0 selects X, bit 2 Z (bit 1, Y, is added per cell).
          std::array<std::size_t, 4> columns{};
          for (std::size_t i = 0; i < 4; ++i)
            columns[i] = (xs[i & 1] + zs[i >> 1] * size_x) * size_y;
          for (std::size_t y = 0; y < count[1]; ++y) {
            const std::array<std::size_t, 2> ys{y, next(y, size_y)};
            std::array<float, 8> corners{};
            for (std::size_t corner = 0; corner < 8; ++corner) {
              corners[corner] = buffer[columns[(corner & 1) | ((corner >> 1) & 2)] +
                                       ys[(corner >> 1) & 1]];
            }
            auto filled = fill_cell(output, volume, coarse, {x, y, z}, corners);
            if (!filled) return filled;
          }
        }
      }
      return DensityResult<void>::ok();
    });
  }

  // Whole-cell volumes keep the four X lanes of a cell running side by side;
  // their repeated additions and operand order match fill_cell bit for bit.
  bool fill_whole_cells(std::span<float> output, DensityVolume volume, DensityVolume coarse,
                        std::span<const float> samples) const {
    const auto sizes = volume.sizes();
    std::array<std::size_t, 3> cell{};
    for (std::size_t i = 0; i < 3; ++i) cell[i] = static_cast<std::size_t>(cell_size_[i]);
    bool whole = true;
    for (std::size_t i = 0; i < 3; ++i) {
      if (detail::rem_euclid(volume.minimum()[i], cell_size_[i]) != 0) whole = false;
      if (i != 1 && sizes[i] % cell[i] != 0) whole = false;
      // div_ceil: the top cell can be cut short but still needs its corners.
      const std::size_t cells = (sizes[i] + cell[i] - 1) / cell[i];
      if (coarse.sizes()[i] != cells + 1) whole = false;
    }
    if (!whole || cell[0] % 4 != 0 || cell[1] % 4 != 0 || samples.size() < coarse.size()) return false;
    if (output.size() < volume.size()) return false;
    const std::span<float> out = output.subspan(0, volume.size());

    const auto [size_x, size_y, size_z] = sizes;
    const auto [coarse_x, levels, unused_coarse_z] = coarse.sizes();
    (void)unused_coarse_z;
    const auto column = [&](std::size_t x, std::size_t z) -> std::span<const float> {
      return samples.subspan((x + z * coarse_x) * levels, levels);
    };
    for (std::size_t z = 0; z < size_z; ++z) {
      const float alpha_z = static_cast<float>(z % cell[2]) * inverse_[2];
      for (std::size_t x = 0; x < size_x; x += 4) {
        std::array<float, 4> alpha_x{};
        for (std::size_t lane = 0; lane < 4; ++lane)
          alpha_x[lane] = static_cast<float>(x % cell[0] + lane) * inverse_[0];
        const std::size_t cell_x = x / cell[0];
        const std::size_t cell_z = z / cell[2];
        const auto near_0 = column(cell_x, cell_z);
        const auto near_1 = column(cell_x, cell_z + 1);
        const auto far_0 = column(cell_x + 1, cell_z);
        const auto far_1 = column(cell_x + 1, cell_z + 1);
        const auto level = [&](std::size_t y) -> std::array<float, 4> {
          const float near = detail::lerp(alpha_z, near_0[y], near_1[y]);
          const float far = detail::lerp(alpha_z, far_0[y], far_1[y]);
          std::array<float, 4> result{};
          for (std::size_t lane = 0; lane < 4; ++lane)
            result[lane] = detail::lerp(alpha_x[lane], near, far);
          return result;
        };
        const std::size_t base = (x + z * size_x) * size_y;
        if (base + 4 * size_y > out.size()) return false;
        const std::span<float> a = out.subspan(base, size_y);
        const std::span<float> b = out.subspan(base + size_y, size_y);
        const std::span<float> c = out.subspan(base + 2 * size_y, size_y);
        const std::span<float> d = out.subspan(base + 3 * size_y, size_y);
        std::array<float, 4> bottom = level(0);
        std::size_t cell_y = 0;
        for (; cell_y < size_y / cell[1]; ++cell_y) {
          const auto top = level(cell_y + 1);
          std::array<float, 4> increment{};
          std::array<float, 4> value{};
          for (std::size_t lane = 0; lane < 4; ++lane) {
            increment[lane] = (top[lane] - bottom[lane]) * inverse_[1];
            value[lane] = bottom[lane] + increment[lane] * 0.0f;
          }
          // `a`/`b`/`c`/`d` are whole columns here; Rust zips cell-sized
          // chunks of them, so each quad lands at this cell's Y offset.
          const std::size_t cell_base = cell_y * cell[1];
          for (std::size_t y = 0; y < cell[1]; y += 4) {
            std::array<std::array<float, 4>, 4> rows{};
            for (auto& row : rows) {
              row = value;
              for (std::size_t lane = 0; lane < 4; ++lane) value[lane] += increment[lane];
            }
            const std::array<std::span<float>, 4> columns_out{a, b, c, d};
            for (std::size_t lane = 0; lane < 4; ++lane) {
              for (std::size_t row = 0; row < 4; ++row)
                columns_out[lane][cell_base + y + row] = rows[row][lane];
            }
          }
          bottom = top;
        }
        // The top cell can be cut short; there each Y is written one at a time.
        if (cell_y * cell[1] < size_y) {
          const auto top = level(cell_y + 1);
          std::array<float, 4> increment{};
          std::array<float, 4> value{};
          for (std::size_t lane = 0; lane < 4; ++lane) {
            increment[lane] = (top[lane] - bottom[lane]) * inverse_[1];
            value[lane] = bottom[lane] + increment[lane] * 0.0f;
          }
          for (std::size_t y = cell_y * cell[1]; y < size_y; ++y) {
            a[y] = value[0];
            b[y] = value[1];
            c[y] = value[2];
            d[y] = value[3];
            for (std::size_t lane = 0; lane < 4; ++lane) value[lane] += increment[lane];
          }
        }
      }
    }
    return true;
  }

  DensityResult<bool> samples_from_lattice(SamplerContext& context, std::span<float> samples,
                                           DensityVolume coarse) const {
    if (!identity_) return DensityResult<bool>::ok(false);
    if (!pointwise_input_ ||
        std::none_of(context.lattice_.begin(), context.lattice_.end(),
                     [&](const LatticeSamples& known) { return known.sampler == *identity_; }))
      return DensityResult<bool>::ok(false);
    auto lattice = std::move(context.lattice_);
    context.lattice_.clear();
    auto result = fill_from_known(context, samples, coarse, lattice);
    context.lattice_ = std::move(lattice);
    if (!result) return DensityResult<bool>::err(*result.error);
    return DensityResult<bool>::ok(true);
  }

  DensityResult<void> fill_from_known(SamplerContext& context, std::span<float> samples,
                                      DensityVolume coarse,
                                      const std::vector<LatticeSamples>& lattice) const {
    const auto [sx, sy, sz] = coarse.sizes();
    struct Missing {
      std::size_t column;
      std::size_t start;
      std::size_t length;
    };
    std::vector<Missing> missing;
    std::vector<std::uint8_t> known(sy, 0);
    for (std::size_t z = 0; z < sz; ++z) {
      for (std::size_t x = 0; x < sx; ++x) {
        const std::size_t column = x + z * sx;
        const std::span<float> target = samples.subspan(column * sy, sy);
        std::fill(known.begin(), known.end(), 0);
        const std::array<std::int32_t, 3> position{
            coarse.coordinate(0, x), coarse.minimum()[1], coarse.coordinate(2, z)};
        for (const auto& piece : lattice) {
          if (piece.sampler != *identity_) continue;
          const auto volume = piece.volume;
          std::array<std::int64_t, 3> relative{};
          for (std::size_t i = 0; i < 3; ++i)
            relative[i] = static_cast<std::int64_t>(position[i]) -
                          static_cast<std::int64_t>(volume.minimum()[i]);
          const auto step = [&](std::size_t axis) {
            return static_cast<std::int64_t>(cell_size_[axis]);
          };
          if (relative[0] < 0 || relative[2] < 0 || relative[0] % step(0) != 0 ||
              relative[1] % step(1) != 0 || relative[2] % step(2) != 0)
            continue;
          const auto px = static_cast<std::size_t>(relative[0] / step(0));
          const auto pz = static_cast<std::size_t>(relative[2] / step(2));
          if (px >= volume.sizes()[0] || pz >= volume.sizes()[2]) continue;
          const std::size_t source_column =
              (px + pz * volume.sizes()[0]) * volume.sizes()[1];
          const std::int64_t offset = relative[1] / step(1);
          for (std::size_t y = 0; y < sy; ++y) {
            const std::int64_t source = static_cast<std::int64_t>(y) + offset;
            if (!known[y] && source >= 0 && source < static_cast<std::int64_t>(volume.sizes()[1])) {
              target[y] = piece.values[source_column + static_cast<std::size_t>(source)];
              known[y] = 1;
            }
          }
        }
        std::size_t y = 0;
        while (y < sy) {
          if (known[y]) {
            ++y;
            continue;
          }
          const std::size_t start = y;
          while (y < sy && !known[y]) ++y;
          missing.push_back(Missing{column, start, y - start});
        }
      }
    }
    if (missing.empty()) return DensityResult<void>::ok();

    const std::size_t columns = sx * sz;
    const std::size_t runs = static_cast<std::size_t>(
        std::count_if(missing.begin(), missing.end(),
                      [](const Missing& run) { return run.column == 0; }));
    bool uniform = missing.size() == runs * columns;
    if (uniform) {
      for (std::size_t column = 0; column < columns && uniform; ++column) {
        for (std::size_t run = 0; run < runs; ++run) {
          const Missing& a = missing[column * runs + run];
          const Missing& b = missing[run];
          if (a.column != column || a.start != b.start || a.length != b.length) uniform = false;
        }
      }
    }
    if (uniform) {
      // The same Y runs in every column (the top layer): one volume each.
      for (std::size_t run = 0; run < runs; ++run) {
        const Missing& piece = missing[run];
        auto volume_result = DensityVolume::make(
            {static_cast<std::int32_t>(sx), static_cast<std::int32_t>(piece.length),
             static_cast<std::int32_t>(sz)},
            {coarse.minimum()[0], coarse.coordinate(1, piece.start), coarse.minimum()[2]},
            coarse.steps());
        if (!volume_result) return DensityResult<void>::err(*volume_result.error);
        const DensityVolume volume = *volume_result;
        auto filled = context.with_buffer(
            volume.size(), [&](SamplerContext& ctx, std::span<float> values) -> DensityResult<void> {
              auto sampled = input_->sample_volume(ctx, values, volume);
              if (!sampled) return sampled;
              for (std::size_t column = 0; column < columns; ++column) {
                const std::size_t base = column * sy + piece.start;
                std::copy_n(values.begin() + static_cast<std::ptrdiff_t>(column * piece.length),
                            piece.length, samples.begin() + static_cast<std::ptrdiff_t>(base));
              }
              return DensityResult<void>::ok();
            });
        if (!filled) return filled;
      }
    } else {
      for (const Missing& piece : missing) {
        const std::size_t x = piece.column % sx;
        const std::size_t z = piece.column / sx;
        auto volume_result = DensityVolume::make(
            {1, static_cast<std::int32_t>(piece.length), 1},
            {coarse.coordinate(0, x), coarse.coordinate(1, piece.start), coarse.coordinate(2, z)},
            coarse.steps());
        if (!volume_result) return DensityResult<void>::err(*volume_result.error);
        const DensityVolume volume = *volume_result;
        auto filled = context.with_buffer(
            volume.size(), [&](SamplerContext& ctx, std::span<float> values) -> DensityResult<void> {
              auto sampled = input_->sample_volume(ctx, values, volume);
              if (!sampled) return sampled;
              const std::size_t base = piece.column * sy + piece.start;
              std::copy_n(values.begin(), piece.length,
                          samples.begin() + static_cast<std::ptrdiff_t>(base));
              return DensityResult<void>::ok();
            });
        if (!filled) return filled;
      }
    }
    return DensityResult<void>::ok();
  }

  DensityResult<void> fill_cell(std::span<float> output, DensityVolume volume, DensityVolume coarse,
                                std::array<std::size_t, 3> cell,
                                const std::array<float, 8>& corners) const {
    std::array<std::int32_t, 3> offset{};
    std::array<std::int32_t, 3> start{};
    std::array<std::int32_t, 3> end{};
    for (std::size_t i = 0; i < 3; ++i) {
      offset[i] = detail::wrapping_add(
          detail::wrapping_add(coarse.minimum()[i],
                               detail::wrapping_mul(static_cast<std::int32_t>(cell[i]), cell_size_[i])),
          detail::wrapping_neg(volume.minimum()[i]));
      start[i] = std::max(detail::wrapping_neg(offset[i]), 0);
      end[i] = detail::wrapping_sub(
          std::min(cell_size_[i], detail::wrapping_sub(static_cast<std::int32_t>(volume.sizes()[i]),
                                                       offset[i])),
          1);
    }
    if (end[1] < start[1]) return DensityResult<void>::ok();
    const std::size_t length = static_cast<std::size_t>(static_cast<std::int64_t>(end[1]) -
                                                        static_cast<std::int64_t>(start[1]) + 1);
    const std::size_t output_len = output.size();
    const auto to_usize = [](std::int32_t value) -> std::optional<std::size_t> {
      if (value < 0) return std::nullopt;
      return static_cast<std::size_t>(value);
    };
    for (std::int64_t zi = start[2]; zi <= end[2]; ++zi) {
      const std::int32_t z = static_cast<std::int32_t>(zi);
      const float alpha_z = static_cast<float>(z) * inverse_[2];
      const float z00 = detail::lerp(alpha_z, corners[0], corners[4]);
      const float z01 = detail::lerp(alpha_z, corners[2], corners[6]);
      const float z10 = detail::lerp(alpha_z, corners[1], corners[5]);
      const float z11 = detail::lerp(alpha_z, corners[3], corners[7]);
      const auto column = [&](std::int32_t x) {
        const float alpha_x = static_cast<float>(x) * inverse_[0];
        const float low = detail::lerp(alpha_x, z00, z10);
        const float high = detail::lerp(alpha_x, z01, z11);
        const float increment = (high - low) * inverse_[1];
        const float value = low + increment * static_cast<float>(start[1]);
        std::optional<std::size_t> index;
        const auto ox = to_usize(detail::wrapping_add(offset[0], x));
        const auto oy = to_usize(detail::wrapping_add(offset[1], start[1]));
        const auto oz = to_usize(detail::wrapping_add(offset[2], z));
        if (ox && oy && oz) {
          index = volume.index({*ox, *oy, *oz});
          if (index && (*index > output_len || output_len - *index < length)) index.reset();
        }
        return std::tuple<std::optional<std::size_t>, float, float>{index, value, increment};
      };
      // A row four columns wide runs four independent addition chains at once.
      if (static_cast<std::int64_t>(end[0]) - static_cast<std::int64_t>(start[0]) == 3) {
        std::array<std::int32_t, 4> xs{};
        std::array<decltype(column(0)), 4> cols{};
        for (std::size_t i = 0; i < 4; ++i) {
          xs[i] = detail::wrapping_add(start[0], static_cast<std::int32_t>(i));
          cols[i] = column(xs[i]);
        }
        std::array<std::optional<std::size_t>, 4> starts{};
        for (std::size_t i = 0; i < 4; ++i) starts[i] = std::get<0>(cols[i]);
        auto rows = four_columns(output, starts, length);
        if (rows) {
          std::array<float, 4> values{};
          std::array<float, 4> increments{};
          for (std::size_t lane = 0; lane < 4; ++lane) {
            values[lane] = std::get<1>(cols[lane]);
            increments[lane] = std::get<2>(cols[lane]);
          }
          for (std::size_t y = 0; y < length; ++y) {
            for (std::size_t lane = 0; lane < 4; ++lane) (*rows)[lane][y] = values[lane];
            for (std::size_t lane = 0; lane < 4; ++lane) values[lane] += increments[lane];
          }
          continue;
        }
      }
      for (std::int64_t xi = start[0]; xi <= end[0]; ++xi) {
        const auto col = column(static_cast<std::int32_t>(xi));
        if (!std::get<0>(col))
          return DensityResult<void>::err(SampleError::from_volume(DensityError::VolumeTooLarge));
        const std::size_t index = *std::get<0>(col);
        float value = std::get<1>(col);
        const float increment = std::get<2>(col);
        for (std::size_t y = 0; y < length; ++y) {
          output[index + y] = value;
          // Repeated addition is observable; multiplication does not round alike.
          value += increment;
        }
      }
    }
    return DensityResult<void>::ok();
  }

  // Four disjoint, ascending, non-overlapping output columns, if all starts are valid.
  static std::optional<std::array<std::span<float>, 4>> four_columns(
      std::span<float> output, std::array<std::optional<std::size_t>, 4> starts, std::size_t length) {
    std::array<std::size_t, 4> s{};
    for (std::size_t i = 0; i < 4; ++i) {
      if (!starts[i]) return std::nullopt;
      s[i] = *starts[i];
    }
    if (s[1] < s[0] || s[2] < s[1] || s[3] < s[2]) return std::nullopt;
    if (s[1] - s[0] < length || s[2] - s[1] < length || s[3] - s[2] < length) return std::nullopt;
    if (s[3] > output.size() || output.size() - s[3] < length) return std::nullopt;
    return std::array<std::span<float>, 4>{output.subspan(s[0], length), output.subspan(s[1], length),
                                           output.subspan(s[2], length), output.subspan(s[3], length)};
  }

  std::shared_ptr<const DensitySampler> input_;
  std::array<std::int32_t, 3> cell_size_{};
  std::array<float, 3> inverse_{};
  bool pointwise_input_ = false;
  std::optional<LatticeSamples::Key> identity_;
};

} // namespace facile::core
