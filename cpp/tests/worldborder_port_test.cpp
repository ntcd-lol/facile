#include "facile/renderer/worldborder.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

using namespace facile::renderer;
using facile::core::BorderStatus;

namespace {

bool near(double a, double b, double eps = 1.0e-9) { return std::abs(a - b) <= eps; }

bool check(bool condition, const char* label) {
  if (!condition) std::cerr << "worldborder_port_test: " << label << '\n';
  return condition;
}

}  // namespace

int main() {
  // status_color matches BorderStatus.getColor.
  if (!check(status_color(BorderStatus::Growing) == 0x40FF80u, "status_color growing")) return 1;
  if (!check(status_color(BorderStatus::Shrinking) == 0xFF3030u, "status_color shrinking")) return 1;
  if (!check(status_color(BorderStatus::Stationary) == 0x20A0FFu, "status_color stationary")) return 1;

  // Java min/max/clamp signed-zero and NaN rules.
  if (!check(std::signbit(jmin(0.0, -0.0)) && std::signbit(jmin(-0.0, 0.0)), "jmin signed zero")) return 1;
  if (!check(!std::signbit(jmax(0.0, -0.0)) && !std::signbit(jmax(-0.0, 0.0)), "jmax signed zero")) return 1;
  if (!check(std::isnan(jmin(std::numeric_limits<double>::quiet_NaN(), 1.0)), "jmin nan a")) return 1;
  if (!check(std::isnan(jmin(1.0, std::numeric_limits<double>::quiet_NaN())), "jmin nan b")) return 1;
  if (!check(jclamp(-1.0, 0.0, 2.0) == 0.0 && jclamp(3.0, 0.0, 2.0) == 2.0 && jclamp(1.0, 0.0, 2.0) == 1.0,
             "jclamp")) {
    return 1;
  }

  // Rust worldborder.rs lerp_and_distance.
  {
    WorldBorder b;
    b.set_size(100.0);
    if (!check(near(b.distance(0.0, 0.0), 50.0), "distance center")) return 1;
    if (!check(near(b.distance(60.0, 0.0), -10.0), "distance outside")) return 1;
    if (!check(b.contains(49.9, -49.9) && !b.contains(50.0, 0.0), "contains")) return 1;
    b.lerp_to(200.0, 10);
    if (!check(near(b.size(), 100.0), "lerp start size")) return 1;
    if (!check(b.status() == BorderStatus::Growing, "lerp growing")) return 1;
    for (int i = 0; i < 5; ++i) b.tick();
    if (!check(near(b.size(), 150.0), "lerp mid size")) return 1;
    if (!check(b.remaining_ticks() == 5, "lerp mid ticks")) return 1;
    // Bounds at partial tick 0 still use the previous tick's size.
    if (!check(near(b.bounds()[2], 70.0), "bounds prev")) return 1;
    if (!check(near(b.bounds_at(1.0F)[2], 75.0), "bounds partial 1")) return 1;
    for (int i = 0; i < 5; ++i) b.tick();
    if (!check(near(b.size(), 200.0) && b.remaining_ticks() == 0, "lerp done")) return 1;
    // An instant change and clamping a body inside.
    b.lerp_to(10.0, 0);
    if (!check(near(b.size(), 10.0), "instant size")) return 1;
    if (!check(b.status() == BorderStatus::Stationary, "instant stationary")) return 1;
    const auto clamped = b.clamp_point(100.0, -100.0, 0.3);
    if (!check(near(clamped[0], 4.7) && near(clamped[1], -4.7), "clamp point")) return 1;
    b.set_center({10.0, 0.0});
    const auto bounds = b.bounds();
    if (!check(near(bounds[0], 5.0) && near(bounds[1], -5.0) && near(bounds[2], 15.0) && near(bounds[3], 5.0),
               "center bounds")) {
      return 1;
    }
  }

  // Rust worldborder.rs saved_form_round_trips.
  {
    WorldBorder b;
    b.set_size(500.0);
    b.set_center({3.5, -7.0});
    b.damage_per_block = 1.5;
    b.warning_distance = 9;
    const WorldBorder back = WorldBorder::unpack(b.pack());
    if (!check(back == b, "round trip")) return 1;
  }

  // Default values match Rust Default.
  {
    WorldBorder b;
    if (!check(near(b.size(), kMaxBorderSize), "default size")) return 1;
    if (!check(b.center() == std::array<double, 2>{0.0, 0.0}, "default center")) return 1;
    if (!check(b.absolute_max_size() == 29'999'984, "default absolute max")) return 1;
    if (!check(near(b.damage_per_block, 0.2), "default damage")) return 1;
    if (!check(near(b.safe_zone, 5.0), "default safe zone")) return 1;
    if (!check(b.warning_distance == 5, "default warning distance")) return 1;
    if (!check(b.warning_time == 300, "default warning time")) return 1;
    if (!check(b.status() == BorderStatus::Stationary, "default status")) return 1;
  }

  // warning_strength/border_warning: at distance >= warning distance -> 0, closer -> >0.
  {
    WorldBorder b;
    b.set_size(100.0);
    b.warning_distance = 5;
    b.warning_time = 300;
    if (!check(b.warning_strength(0.0, 0.0) == 0.0F, "warning far")) return 1;
    const float near_wall = b.warning_strength(48.0, 0.0);  // 2 blocks from edge
    if (!check(near_wall > 0.0F && near_wall <= 1.0F, "warning near")) return 1;
    // border_warning direct: moving border can widen warning distance.
    const float moving = border_warning(10.0F, 5, 300, 1.0, 100.0);
    if (!check(moving > 0.0F, "warning moving")) return 1;
  }

  std::cout << "ok\n";
  return 0;
}
