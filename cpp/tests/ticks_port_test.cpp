#include "facile/core/ticks.hpp"

#include <iostream>

int main() {
  using namespace facile::core;
  if (tick_priority_by_value(-100) != TickPriority::ExtremelyHigh) return 1;
  if (tick_priority_by_value(100) != TickPriority::ExtremelyLow) return 1;
  if (tick_priority_by_value(0) != TickPriority::Normal) return 1;

  ChunkTicks ticks;
  ScheduledTick a{TickTypeId{1}, BlockPos{0,0,0}, 5, TickPriority::Normal, 0};
  ScheduledTick b{TickTypeId{1}, BlockPos{1,0,0}, 3, TickPriority::Normal, 0};
  ScheduledTick dup{TickTypeId{1}, BlockPos{0,0,0}, 4, TickPriority::Normal, 0};
  if (!ticks.schedule(a)) return 1;
  if (!ticks.schedule(b)) return 1;
  if (ticks.schedule(dup)) { std::cerr << "dup should fail\n"; return 1; } // first schedule wins
  if (ticks.count() != 2) return 1;
  auto first = ticks.poll();
  if (!first || first->trigger_tick != 3) { std::cerr << "order\n"; return 1; } // trigger 3 first
  auto second = ticks.poll();
  if (!second || second->trigger_tick != 5) return 1;
  std::cout << "ok\n";
  return 0;
}
