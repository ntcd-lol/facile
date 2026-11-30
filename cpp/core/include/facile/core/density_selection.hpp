#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core {

namespace density_selection_detail {

using SelectionPosition = std::array<std::int32_t, 3>;

enum class SelectionDensityError {
  NonpositiveDimensions,
  NonpositiveSteps,
  VolumeTooLarge,
  BufferTooShort,
};

struct SelectionSampleError {
  enum class Kind : std::uint8_t {
    Volume,
    ZeroGradientPeriod,
    ExactBufferSizeRequired,
    CacheIdOutOfRange,
    RecursiveCache,
    SurfaceRequiresSingleLayer,
    SurfaceSearchOverflow,
  };

  Kind kind = Kind::Volume;
  SelectionDensityError volume = SelectionDensityError::BufferTooShort;

  [[nodiscard]] static constexpr SelectionSampleError from_volume(SelectionDensityError error) noexcept {
    return SelectionSampleError{Kind::Volume, error};
  }
  [[nodiscard]] static constexpr SelectionSampleError plain(Kind kind) noexcept {
    return SelectionSampleError{kind, SelectionDensityError::BufferTooShort};
  }

  friend bool operator==(const SelectionSampleError&, const SelectionSampleError&) = default;
};

struct SelectionScalarResult {
  float value = 0.0f;
  std::optional<SelectionSampleError> error;

  [[nodiscard]] static SelectionScalarResult ok(float v) noexcept { return SelectionScalarResult{v, std::nullopt}; }
  [[nodiscard]] static SelectionScalarResult fail(SelectionSampleError e) noexcept {
    return SelectionScalarResult{0.0f, e};
  }
  [[nodiscard]] bool ok_result() const noexcept { return !error.has_value(); }
};

// std::nullopt means success, matching Rust's Result<(), SampleError>.
using SelectionVolumeResult = std::optional<SelectionSampleError>;

class SelectionDensityVolume;
struct SelectionDensityVolumeResult;

// Bounded strided volume, flat layout Z, X, Y (Y innermost). Coordinate
// arithmetic keeps Java's i32 wrapping, as in the Rust DensityVolume.
class SelectionDensityVolume {
 public:
  using Sizes = std::array<std::size_t, 3>;
  using Coordinates = SelectionPosition;

  [[nodiscard]] static SelectionDensityVolumeResult create(Coordinates sizes, Coordinates minimum,
                                                           Coordinates steps);

  [[nodiscard]] Sizes sizes() const noexcept { return sizes_; }
  [[nodiscard]] Coordinates minimum() const noexcept { return minimum_; }
  [[nodiscard]] Coordinates steps() const noexcept { return steps_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

  [[nodiscard]] std::int32_t coordinate(std::size_t axis, std::size_t index) const noexcept {
    const auto scaled = static_cast<std::uint32_t>(static_cast<std::int32_t>(index)) *
                        static_cast<std::uint32_t>(steps_[axis]);
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(minimum_[axis]) + scaled);
  }

  friend bool operator==(const SelectionDensityVolume&, const SelectionDensityVolume&) = default;

 private:
  SelectionDensityVolume(Sizes sizes, Coordinates minimum, Coordinates steps, std::size_t size)
      : sizes_(sizes), minimum_(minimum), steps_(steps), size_(size) {}

  Sizes sizes_{1, 1, 1};
  Coordinates minimum_{0, 0, 0};
  Coordinates steps_{1, 1, 1};
  std::size_t size_ = 1;
};

struct SelectionDensityVolumeResult {
  std::optional<SelectionDensityVolume> value;
  std::optional<SelectionDensityError> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

inline SelectionDensityVolumeResult SelectionDensityVolume::create(Coordinates sizes, Coordinates minimum,
                                                                    Coordinates steps) {
  for (auto value : sizes) {
    if (value <= 0) return {std::nullopt, SelectionDensityError::NonpositiveDimensions};
  }
  for (auto value : steps) {
    if (value <= 0) return {std::nullopt, SelectionDensityError::NonpositiveSteps};
  }
  std::size_t total = 1;
  const auto limit = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  for (auto value : sizes) {
    const auto dimension = static_cast<std::size_t>(value);
    if (total > limit / dimension) return {std::nullopt, SelectionDensityError::VolumeTooLarge};
    total *= dimension;
  }
  return {SelectionDensityVolume({static_cast<std::size_t>(sizes[0]), static_cast<std::size_t>(sizes[1]),
                                  static_cast<std::size_t>(sizes[2])},
                                 minimum, steps, total),
           std::nullopt};
}

[[nodiscard]] inline SelectionVolumeResult check_buffer(std::span<const float> buffer,
                                                         const SelectionDensityVolume& volume) {
  if (buffer.size() < volume.size()) {
    return SelectionSampleError::from_volume(SelectionDensityError::BufferTooShort);
  }
  return std::nullopt;
}

[[nodiscard]] inline SelectionVolumeResult check_exact_buffer(std::span<const float> buffer,
                                                              const SelectionDensityVolume& volume) {
  if (auto error = check_buffer(buffer, volume)) return error;
  if (buffer.size() != volume.size()) return SelectionSampleError::plain(SelectionSampleError::Kind::ExactBufferSizeRequired);
  return std::nullopt;
}

template <class F>
SelectionVolumeResult visit(SelectionDensityVolume volume, F&& cell) {
  const auto sizes = volume.sizes();
  std::size_t index = 0;
  for (std::size_t z = 0; z < sizes[2]; ++z) {
    const auto bz = volume.coordinate(2, z);
    for (std::size_t x = 0; x < sizes[0]; ++x) {
      const auto bx = volume.coordinate(0, x);
      for (std::size_t y = 0; y < sizes[1]; ++y) {
        if (auto error = cell(index, SelectionPosition{bx, volume.coordinate(1, y), bz})) return error;
        ++index;
      }
    }
  }
  return std::nullopt;
}

class SelectionSampler;
using SelectionSamplerPtr = std::shared_ptr<const SelectionSampler>;

class SelectionSamplerContext {
 public:
  SelectionSamplerContext() = default;

  // Scratch buffers are worker-owned and reused after nested sampling errors.
  template <class F>
  auto with_buffer(std::size_t size, F&& sample)
      -> decltype(sample(*this, std::declval<std::span<float>&>())) {
    std::vector<float> buffer;
    if (!scratch_.empty()) {
      buffer = std::move(scratch_.back());
      scratch_.pop_back();
    }
    buffer.resize(size, 0.0f);
    std::span<float> view(buffer.data(), buffer.size());
    auto result = sample(*this, view);
    scratch_.push_back(std::move(buffer));
    return result;
  }

  [[nodiscard]] std::size_t scratch_size() const noexcept { return scratch_.size(); }
  void clear_scratch() noexcept { scratch_.clear(); }

 private:
  std::vector<std::vector<float>> scratch_;
};

class SelectionSampler {
 public:
  virtual ~SelectionSampler() = default;

  [[nodiscard]] virtual SelectionScalarResult sample_value(SelectionSamplerContext&,
                                                           const SelectionPosition& position) const = 0;

  [[nodiscard]] virtual SelectionVolumeResult sample_volume(SelectionSamplerContext& context,
                                                             std::span<float> buffer,
                                                             SelectionDensityVolume volume) const {
    if (auto error = check_buffer(buffer, volume)) return error;
    return visit(volume, [&](std::size_t index, const SelectionPosition& position) -> SelectionVolumeResult {
      auto result = sample_value(context, position);
      if (result.error) return result.error;
      buffer[index] = result.value;
      return std::nullopt;
    });
  }

  // Rust's sample_needed default delegates to sample_volume; the other values
  // in the buffer need not be the ones a caller reads.
  [[nodiscard]] virtual SelectionVolumeResult sample_needed(SelectionSamplerContext& context,
                                                             std::span<float> buffer,
                                                             SelectionDensityVolume volume,
                                                             std::span<const std::uint64_t>) const {
    return sample_volume(context, buffer, volume);
  }
};

class SelectionConstantSampler final : public SelectionSampler {
 public:
  explicit SelectionConstantSampler(float v) noexcept : value(v) {}

  [[nodiscard]] SelectionScalarResult sample_value(SelectionSamplerContext&,
                                                   const SelectionPosition&) const override {
    return SelectionScalarResult::ok(value);
  }

  [[nodiscard]] SelectionVolumeResult sample_volume(SelectionSamplerContext&, std::span<float> buffer,
                                                     SelectionDensityVolume volume) const override {
    if (auto error = check_buffer(buffer, volume)) return error;
    std::fill(buffer.begin(), buffer.end(), value);
    return std::nullopt;
  }

  float value;
};

class RangeChoiceSampler final : public SelectionSampler {
 public:
  RangeChoiceSampler(SelectionSamplerPtr selector, float min, float max, SelectionSamplerPtr inside,
                     SelectionSamplerPtr outside)
      : input(std::move(selector)),
        min_inclusive(min),
        max_exclusive(max),
        when_in_range(std::move(inside)),
        when_out_of_range(std::move(outside)) {
    if (!input || !when_in_range || !when_out_of_range) {
      throw std::invalid_argument("RangeChoiceSampler requires three samplers");
    }
  }

  [[nodiscard]] bool contains(float value) const noexcept {
    return value >= min_inclusive && value < max_exclusive;
  }

  // Rust selects on the float bits, preserving NaN payloads and signed zeros.
  void choose(std::span<float> in_range, std::span<const float> selector,
              std::span<const float> outside) const noexcept {
    const auto count = std::min({in_range.size(), selector.size(), outside.size()});
    for (std::size_t index = 0; index < count; ++index) {
      const auto flag = static_cast<std::uint32_t>(contains(selector[index]) ? 1u : 0u);
      const std::uint32_t keep = 0u - flag;  // wrapping_neg: 0xffff'ffff when kept
      const auto value_bits = std::bit_cast<std::uint32_t>(in_range[index]);
      const auto outside_bits = std::bit_cast<std::uint32_t>(outside[index]);
      in_range[index] = std::bit_cast<float>((value_bits & keep) | (outside_bits & ~keep));
    }
  }

  [[nodiscard]] SelectionScalarResult sample_value(SelectionSamplerContext& context,
                                                   const SelectionPosition& position) const override {
    auto selected = input->sample_value(context, position);
    if (selected.error) return selected;
    if (contains(selected.value)) return when_in_range->sample_value(context, position);
    return when_out_of_range->sample_value(context, position);
  }

  [[nodiscard]] SelectionVolumeResult sample_volume(SelectionSamplerContext& context,
                                                     std::span<float> buffer,
                                                     SelectionDensityVolume volume) const override {
    if (auto error = check_exact_buffer(buffer, volume)) return error;
    // Vanilla evaluates the in-range branch before the selector in bulk.
    if (auto error = when_in_range->sample_volume(context, buffer, volume)) return error;
    return context.with_buffer(volume.size(), [&](SelectionSamplerContext& inner,
                                                  std::span<float> selector) -> SelectionVolumeResult {
      if (auto error = input->sample_volume(inner, selector, volume)) return error;
      return inner.with_buffer(volume.size(), [&](SelectionSamplerContext& nested,
                                                  std::span<float> outside) -> SelectionVolumeResult {
        if (auto error = when_out_of_range->sample_volume(nested, outside, volume)) return error;
        choose(buffer, std::span<const float>(selector.data(), selector.size()),
               std::span<const float>(outside.data(), outside.size()));
        return std::nullopt;
      });
    });
  }

  SelectionSamplerPtr input;
  float min_inclusive;
  float max_exclusive;
  SelectionSamplerPtr when_in_range;
  SelectionSamplerPtr when_out_of_range;
};

class SelectionValues {
 public:
  [[nodiscard]] static SelectionValues constant(float value) noexcept {
    return SelectionValues(value, std::span<const float>{}, false);
  }
  [[nodiscard]] static SelectionValues from_buffer(std::span<const float> buffer) noexcept {
    return SelectionValues(0.0f, buffer, true);
  }

  [[nodiscard]] float get(std::size_t index) const noexcept {
    return buffered_ ? buffer_[index] : constant_;
  }

 private:
  SelectionValues(float value, std::span<const float> buffer, bool buffered) noexcept
      : constant_(value), buffer_(buffer), buffered_(buffered) {}

  float constant_;
  std::span<const float> buffer_;
  bool buffered_;
};

// An explicitly compiled value: a literal constant avoids scratch allocation.
class DensityValue {
 public:
  [[nodiscard]] static DensityValue constant(float value) { return DensityValue(value); }
  [[nodiscard]] static DensityValue sampler(SelectionSamplerPtr value) {
    if (!value) throw std::invalid_argument("DensityValue::sampler requires a sampler");
    return DensityValue(std::move(value));
  }

  [[nodiscard]] bool is_constant() const noexcept { return std::holds_alternative<float>(value_); }

  [[nodiscard]] SelectionScalarResult sample_value(SelectionSamplerContext& context,
                                                   const SelectionPosition& position) const {
    if (const auto* value = std::get_if<float>(&value_)) return SelectionScalarResult::ok(*value);
    return std::get<SelectionSamplerPtr>(value_)->sample_value(context, position);
  }

  // Bit y of each column marks the Ys whose alpha reads this value. Constants
  // and volumes taller than 64 need no mask (Rust returns None).
  [[nodiscard]] std::optional<std::vector<std::uint64_t>> needed(std::span<const float> alpha,
                                                                 const SelectionDensityVolume& volume,
                                                                 bool (*reads)(float)) const {
    const auto size_y = volume.sizes()[1];
    if (is_constant() || size_y > 64) return std::nullopt;
    const auto columns = volume.size() / size_y;
    std::vector<std::uint64_t> masks;
    masks.reserve(columns);
    for (std::size_t column = 0; column < columns; ++column) {
      std::uint64_t bits = 0;
      for (std::size_t y = 0; y < size_y; ++y) {
        if (reads(alpha[column * size_y + y])) bits |= std::uint64_t{1} << y;
      }
      masks.push_back(bits);
    }
    return masks;
  }

  template <class F>
  SelectionVolumeResult with_volume(SelectionSamplerContext& context, const SelectionDensityVolume& volume,
                                    const std::optional<std::vector<std::uint64_t>>& needed,
                                    F&& use_values) const {
    if (const auto* value = std::get_if<float>(&value_)) {
      return use_values(context, SelectionValues::constant(*value));
    }
    const auto& sampler = std::get<SelectionSamplerPtr>(value_);
    return context.with_buffer(
        volume.size(), [&](SelectionSamplerContext& inner, std::span<float> buffer) -> SelectionVolumeResult {
          SelectionVolumeResult error;
          if (needed) {
            error = sampler->sample_needed(inner, buffer, volume,
                                           std::span<const std::uint64_t>(needed->data(), needed->size()));
          } else {
            error = sampler->sample_volume(inner, buffer, volume);
          }
          if (error) return error;
          return use_values(inner, SelectionValues::from_buffer(std::span<const float>(buffer.data(), buffer.size())));
        });
  }

 private:
  explicit DensityValue(float value) : value_(value) {}
  explicit DensityValue(SelectionSamplerPtr value) : value_(std::move(value)) {}

  std::variant<float, SelectionSamplerPtr> value_;
};

class LerpSampler final : public SelectionSampler {
 public:
  LerpSampler(SelectionSamplerPtr alpha_sampler, DensityValue first_value, DensityValue second_value)
      : alpha(std::move(alpha_sampler)), first(std::move(first_value)), second(std::move(second_value)) {
    if (!alpha) throw std::invalid_argument("LerpSampler requires an alpha sampler");
  }

  // Rust's exact endpoint shortcuts matter for signed zeros and NaN payloads.
  [[nodiscard]] static float interpolate(float a, float first_value, float second_value) noexcept {
    if (a == 0.0f) return first_value;
    if (a == 1.0f) return second_value;
    return first_value + a * (second_value - first_value);
  }

  [[nodiscard]] SelectionScalarResult sample_value(SelectionSamplerContext& context,
                                                   const SelectionPosition& position) const override {
    auto a = alpha->sample_value(context, position);
    if (a.error) return a;
    if (a.value == 0.0f) return first.sample_value(context, position);
    if (a.value == 1.0f) return second.sample_value(context, position);
    auto low = first.sample_value(context, position);
    if (low.error) return low;
    auto high = second.sample_value(context, position);
    if (high.error) return high;
    return SelectionScalarResult::ok(interpolate(a.value, low.value, high.value));
  }

  [[nodiscard]] SelectionVolumeResult sample_volume(SelectionSamplerContext& context, std::span<float> buffer,
                                                     SelectionDensityVolume volume) const override {
    if (auto error = check_exact_buffer(buffer, volume)) return error;
    if (auto error = alpha->sample_volume(context, buffer, volume)) return error;
    // first is unread where alpha == 1; second is unread where alpha == 0.
    const auto alpha_values = std::span<const float>(buffer.data(), buffer.size());
    const auto first_needed = first.needed(alpha_values, volume, [](float a) { return a != 1.0f; });
    const auto second_needed = second.needed(alpha_values, volume, [](float a) { return a != 0.0f; });
    return first.with_volume(
        context, volume, first_needed,
        [&](SelectionSamplerContext& inner, const SelectionValues& low) -> SelectionVolumeResult {
          return second.with_volume(
              inner, volume, second_needed,
              [&](SelectionSamplerContext&, const SelectionValues& high) -> SelectionVolumeResult {
                for (std::size_t index = 0; index < buffer.size(); ++index) {
                  buffer[index] = interpolate(buffer[index], low.get(index), high.get(index));
                }
                return std::nullopt;
              });
        });
  }

  SelectionSamplerPtr alpha;
  DensityValue first;
  DensityValue second;
};

struct InvalidIntervals {
  [[nodiscard]] static constexpr const char* message() noexcept {
    return "compiled interval selection requires one more branch than thresholds, at most 256 branches";
  }
  friend bool operator==(const InvalidIntervals&, const InvalidIntervals&) = default;
};

class IntervalSelectSampler;
struct IntervalSelectResult;

// Threshold order is preserved, including NaNs and equal thresholds.
class IntervalSelectSampler final : public SelectionSampler {
 public:
  [[nodiscard]] static IntervalSelectResult make(SelectionSamplerPtr selector,
                                                  std::vector<float> thresholds,
                                                  std::vector<SelectionSamplerPtr> branches);

  [[nodiscard]] SelectionScalarResult sample_value(SelectionSamplerContext& context,
                                                   const SelectionPosition& position) const override {
    auto value = input_->sample_value(context, position);
    if (value.error) return value;
    return branches_[select(value.value)]->sample_value(context, position);
  }

  [[nodiscard]] SelectionVolumeResult sample_volume(SelectionSamplerContext& context, std::span<float> buffer,
                                                     SelectionDensityVolume volume) const override {
    if (auto error = check_exact_buffer(buffer, volume)) return error;
    const auto max_total = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(float);
    if (volume.size() > max_total / branches_.size()) {
      return SelectionSampleError::from_volume(SelectionDensityError::VolumeTooLarge);
    }
    if (auto error = input_->sample_volume(context, buffer, volume)) return error;
    const auto total = volume.size() * branches_.size();
    return context.with_buffer(total, [&](SelectionSamplerContext& inner,
                                          std::span<float> values) -> SelectionVolumeResult {
      for (std::size_t branch = 0; branch < branches_.size(); ++branch) {
        if (auto error = branches_[branch]->sample_volume(
                inner, values.subspan(branch * volume.size(), volume.size()), volume)) {
          return error;
        }
      }
      // All children return before any output selection is applied.
      for (std::size_t index = 0; index < buffer.size(); ++index) {
        buffer[index] = values[select(buffer[index]) * volume.size() + index];
      }
      return std::nullopt;
    });
  }

 private:
  IntervalSelectSampler(SelectionSamplerPtr selector, std::vector<float> thresholds,
                        std::vector<SelectionSamplerPtr> branches)
      : input_(std::move(selector)), thresholds_(std::move(thresholds)), branches_(std::move(branches)) {}

  [[nodiscard]] std::size_t select(float value) const noexcept {
    for (std::size_t index = 0; index < thresholds_.size(); ++index) {
      if (value < thresholds_[index]) return index;
    }
    return branches_.size() - 1;
  }

  SelectionSamplerPtr input_;
  std::vector<float> thresholds_;
  std::vector<SelectionSamplerPtr> branches_;
};

struct IntervalSelectResult {
  std::optional<IntervalSelectSampler> value;
  std::optional<InvalidIntervals> error;
  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

inline IntervalSelectResult IntervalSelectSampler::make(SelectionSamplerPtr selector,
                                                         std::vector<float> thresholds,
                                                         std::vector<SelectionSamplerPtr> branches) {
  const auto invalid = branches.size() > 256 ||
                       thresholds.size() == std::numeric_limits<std::size_t>::max() ||
                       thresholds.size() + 1 != branches.size();
  if (invalid || !selector) return {std::nullopt, InvalidIntervals{}};
  return {IntervalSelectSampler(std::move(selector), std::move(thresholds), std::move(branches)),
          std::nullopt};
}

}  // namespace density_selection_detail

// Public API ported from horizon-core's density::selection module.
using density_selection_detail::DensityValue;
using density_selection_detail::IntervalSelectResult;
using density_selection_detail::IntervalSelectSampler;
using density_selection_detail::InvalidIntervals;
using density_selection_detail::LerpSampler;
using density_selection_detail::RangeChoiceSampler;
using density_selection_detail::SelectionConstantSampler;
using density_selection_detail::SelectionDensityError;
using density_selection_detail::SelectionDensityVolume;
using density_selection_detail::SelectionDensityVolumeResult;
using density_selection_detail::SelectionPosition;
using density_selection_detail::SelectionSampleError;
using density_selection_detail::SelectionSampler;
using density_selection_detail::SelectionSamplerContext;
using density_selection_detail::SelectionSamplerPtr;
using density_selection_detail::SelectionScalarResult;
using density_selection_detail::SelectionVolumeResult;

}  // namespace facile::core
