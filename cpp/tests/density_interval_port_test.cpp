#include "facile/core/density_interval.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>

using facile::core::Interval;
using facile::core::IntervalError;
using facile::core::IntervalResult;

namespace {

bool near(float a, float b, float eps = 1.0e-6f) { return std::fabs(a - b) <= eps; }

bool has_error(const IntervalResult& result, IntervalError expected) {
  return !result.has_value() && result.error() == expected;
}

} // namespace

int main() {
  const float inf = std::numeric_limits<float>::infinity();
  const float nan = std::numeric_limits<float>::quiet_NaN();

  // Construction order, NaN rejection, and vanilla's cached [0, 1] zero.
  {
    if (!has_error(Interval::make(1.0f, 0.0f), IntervalError::InvertedBounds)) {
      std::cerr << "inverted bounds\n"; return 1;
    }
    if (!has_error(Interval::make(nan, 1.0f), IntervalError::NanBound)) {
      std::cerr << "NaN bound\n"; return 1;
    }
    const auto zero_one = Interval::make(-0.0f, 1.0f);
    if (!zero_one || std::signbit(zero_one->min())) {
      std::cerr << "[0, 1] canonicalization\n"; return 1;
    }
    const auto neg_zero = Interval::exact(-0.0f);
    if (!neg_zero || !std::signbit(neg_zero->min()) || !std::signbit(neg_zero->max())) {
      std::cerr << "signed zero exact\n"; return 1;
    }
  }

  // NAI equality, containment, intersection and Java's endpoint hash.
  {
    const auto one = Interval::exact(1.0f).value();
    if (!(Interval::NAI == Interval::NAI) || Interval::NAI == one) {
      std::cerr << "NAI equality\n"; return 1;
    }
    if (one.java_hash_code() != static_cast<std::int32_t>(0xF0000000u)) {
      std::cerr << "java_hash_code exact(1)\n"; return 1;
    }
    if (Interval::NAI.java_hash_code() != static_cast<std::int32_t>(0xF8000000u)) {
      std::cerr << "java_hash_code NAI\n"; return 1;
    }
    const Interval range = Interval::make(1.0f, 3.0f).value();
    if (!range.contains(2.0f) || range.contains(3.0001f) || !range.intersects(Interval::make(3.0f, 5.0f).value()) ||
        range.intersects(Interval::make(4.0f, 5.0f).value()) || Interval::NAI.intersects(Interval::INFINITE)) {
      std::cerr << "contains / intersects\n"; return 1;
    }
  }

  // NaN endpoints are ignored when encapsulating; empty and all-NAI inputs differ.
  {
    if (Interval::encapsulating_values(nan, 3.0f) != Interval::exact(3.0f).value()) {
      std::cerr << "encapsulating_values NaN\n"; return 1;
    }
    if (!has_error(Interval::encapsulating(std::span<const Interval>{}), IntervalError::EmptyInput)) {
      std::cerr << "empty encapsulating\n"; return 1;
    }
    const std::array<Interval, 3> values{Interval::NAI, Interval::make(-1.0f, 2.0f).value(),
                                         Interval::make(4.0f, 5.0f).value()};
    if (Interval::encapsulating(std::span<const Interval>(values)) != Interval::make(-1.0f, 5.0f).value()) {
      std::cerr << "encapsulating skips NAI\n"; return 1;
    }
    if (Interval::encapsulating({Interval::NAI, Interval::NAI}) != Interval::NAI) {
      std::cerr << "all NAI encapsulating\n"; return 1;
    }
  }

  // Interval arithmetic bounds, including the multiply_bound zero special case.
  {
    const Interval a = Interval::make(1.0f, 3.0f).value();
    const Interval b = Interval::make(-2.0f, 4.0f).value();
    if (a.add_range(b) != Interval::make(-1.0f, 7.0f).value()) {
      std::cerr << "add_range\n"; return 1;
    }
    if (a.subtract_range(Interval::make(1.0f, 2.0f).value()) != Interval::make(-1.0f, 2.0f).value()) {
      std::cerr << "subtract_range\n"; return 1;
    }
    if (Interval::make(-2.0f, 3.0f).value().multiply_range(Interval::make(-4.0f, 5.0f).value()) !=
        Interval::make(-12.0f, 15.0f).value()) {
      std::cerr << "multiply_range\n"; return 1;
    }
    if (Interval::make(1.0f, 2.0f).value().divide_range(Interval::make(2.0f, 4.0f).value()) !=
        Interval::make(0.25f, 1.0f).value()) {
      std::cerr << "divide_range\n"; return 1;
    }
    if (a.add_range(Interval::NAI) != Interval::NAI) {
      std::cerr << "arithmetic with NAI\n"; return 1;
    }
  }

  // Reciprocal has a distinct branch for each relation to zero.
  {
    if (Interval::exact(0.0f).value().reciprocal() != Interval::NAI) {
      std::cerr << "reciprocal zero\n"; return 1;
    }
    if (Interval::make(-2.0f, 0.0f).value().reciprocal() != Interval::make(-inf, -0.5f).value()) {
      std::cerr << "reciprocal negative\n"; return 1;
    }
    if (Interval::make(0.0f, 4.0f).value().reciprocal() != Interval::make(0.25f, inf).value()) {
      std::cerr << "reciprocal positive\n"; return 1;
    }
    if (Interval::make(-2.0f, 4.0f).value().reciprocal() != Interval::INFINITE) {
      std::cerr << "reciprocal across zero\n"; return 1;
    }
  }

  // Min/max, clamp, even transforms and sign (signed exact zero stays signed).
  {
    const Interval c = Interval::make(-2.0f, 3.0f).value();
    const Interval other = Interval::make(-5.0f, 1.0f).value();
    if (c.minimum(other) != other || c.maximum(other) != c) {
      std::cerr << "minimum / maximum\n"; return 1;
    }
    if (c.clamp(-1.0f, 2.0f) != Interval::make(-1.0f, 2.0f).value() ||
        c.clamp(4.0f, 5.0f) != Interval::exact(4.0f).value() ||
        c.clamp(-5.0f, -4.0f) != Interval::exact(-4.0f).value() ||
        !has_error(c.clamp(2.0f, 1.0f), IntervalError::InvertedBounds)) {
      std::cerr << "clamp\n"; return 1;
    }
    if (c.abs() != Interval::make(0.0f, 3.0f).value() || c.square() != Interval::make(0.0f, 9.0f).value() ||
        c.sign() != Interval::make(-1.0f, 1.0f).value() ||
        !std::signbit(Interval::exact(-0.0f).value().sign().min())) {
      std::cerr << "abs / square / sign\n"; return 1;
    }
  }

  // log maps only endpoints; NaN-mapped bounds are an error, not NAI.
  {
    const auto positive = Interval::make(1.0f, 8.0f).value().log();
    if (!positive || !near(positive->min(), 0.0f) || !near(positive->max(), 2.0794415f)) {
      std::cerr << "log positive\n"; return 1;
    }
    if (Interval::make(-4.0f, -1.0f).value().log() != Interval::NAI) {
      std::cerr << "log negative\n"; return 1;
    }
    const auto crossing = Interval::make(-1.0f, 4.0f).value().log();
    if (!crossing || crossing->min() != -inf || !near(crossing->max(), 1.3862944f)) {
      std::cerr << "log crossing zero\n"; return 1;
    }
    const auto mapped = Interval::make(1.0f, 4.0f).value().map_monotonic([](float v) { return v * v; });
    if (!mapped || *mapped != Interval::make(1.0f, 16.0f).value()) {
      std::cerr << "map_monotonic\n"; return 1;
    }
    const auto bad = Interval::make(1.0f, 2.0f).value().map_monotonic(
        [](float) { return std::numeric_limits<float>::quiet_NaN(); });
    if (!has_error(bad, IntervalError::NanMappedBound)) {
      std::cerr << "NaN mapped bound\n"; return 1;
    }
  }

  // Power: exact exponents, mixed bases, and Java's exponent-zero rule.
  {
    if (Interval::exact(2.0f).value().power(Interval::exact(3.0f).value()) != Interval::exact(8.0f).value() ||
        Interval::make(2.0f, 3.0f).value().power(Interval::exact(2.0f).value()) !=
            Interval::make(4.0f, 9.0f).value() ||
        Interval::exact(-2.0f).value().power(Interval::exact(0.0f).value()) != Interval::exact(1.0f).value() ||
        Interval::exact(-2.0f).value().power(Interval::make(2.0f, 3.0f).value()) !=
            Interval::make(-8.0f, 4.0f).value()) {
      std::cerr << "power\n"; return 1;
    }
  }

  // Lerp endpoints, range combination, and infinite-bound special cases.
  {
    if (Interval::make(0.0f, 1.0f).value().lerp_values(10.0f, 20.0f) != Interval::make(10.0f, 20.0f).value() ||
        Interval::make(0.25f, 0.75f).value().lerp_values(0.0f, 10.0f) != Interval::make(2.5f, 7.5f).value()) {
      std::cerr << "lerp_values\n"; return 1;
    }
    const Interval blended = Interval::make(0.0f, 1.0f)
                                 .value()
                                 .lerp_ranges(Interval::make(0.0f, 1.0f).value(),
                                              Interval::make(10.0f, 20.0f).value());
    if (blended != Interval::make(0.0f, 20.0f).value()) {
      std::cerr << "lerp_ranges\n"; return 1;
    }
    if (Interval::exact(0.0f).value().lerp_values(-inf, inf) != Interval::exact(-inf).value() ||
        Interval::make(0.5f, 0.5f).value().lerp_values(-inf, inf) != Interval::NAI) {
      std::cerr << "lerp infinities\n"; return 1;
    }
  }

  std::cout << "ok\n";
  return 0;
}
