#include "facile/core/tick_generation.hpp"

#include <functional>
#include <iostream>

int main() {
  using namespace facile::core;

  static_assert(TickContainerAccess<ProtoChunkTicks>);
  static_assert(TickContainerAccess<ChunkTicks>);

  const SavedTick first{TickTypeId{7}, BlockPos{3, 64, -2}, 9, TickPriority::High};
  const SavedTick duplicate{TickTypeId{7}, BlockPos{3, 64, -2}, -4, TickPriority::VeryLow};
  const SavedTick other_kind{TickTypeId{8}, BlockPos{3, 64, -2}, 2, TickPriority::Low};

  ProtoChunkTicks proto = ProtoChunkTicks::from_saved({first, duplicate, other_kind});
  if (proto.count() != 2) { std::cerr << "from_saved dedup count\n"; return 1; }

  const auto saved = proto.scheduled_ticks();
  if (saved.size() != 2 || saved[0].delay != 9 || saved[0].priority != TickPriority::High ||
      saved[1].kind.value != 8 || saved[1].delay != 2) {
    std::cerr << "saved list keeps the first request and its order\n"; return 1;
  }

  const ScheduledTick fresh{TickTypeId{9}, BlockPos{5, 0, 6}, 12345, TickPriority::ExtremelyHigh, 77};
  if (!proto.schedule(fresh)) { std::cerr << "new schedule\n"; return 1; }
  if (proto.pack(999).back().delay != 0 || proto.pack(999).back().priority != TickPriority::ExtremelyHigh) {
    std::cerr << "schedule uses zero delay and keeps priority\n"; return 1;
  }

  const ScheduledTick dup{TickTypeId{9}, BlockPos{5, 0, 6}, 1, TickPriority::Low, 1};
  if (proto.schedule(dup) || proto.count() != 3) { std::cerr << "first schedule wins\n"; return 1; }

  if (!proto.has_scheduled(BlockPos{5, 0, 6}, TickTypeId{9}) ||
      proto.has_scheduled(BlockPos{5, 0, 6}, TickTypeId{8}) ||
      !proto.has_scheduled(BlockPos{3, 64, -2}, TickTypeId{7})) {
    std::cerr << "kind/pos membership\n"; return 1;
  }

  auto snapshot = proto.scheduled_ticks();
  snapshot[0].delay = -123;
  if (proto.pack(0).front().delay != 9 || proto.pack(-999999).front().delay != 9 ||
      proto.scheduled_ticks().size() != 3) {
    std::cerr << "pack ignores game time; snapshot is independent\n"; return 1;
  }

  struct GenContainers {
    ProtoChunkTicks origin;
    int misses = 0;
    using Result = TickResult<std::reference_wrapper<ProtoChunkTicks>, int>;
    Result container_at(BlockPos pos) {
      if (pos.x >= 0 && pos.z >= 0) return Result::ok(std::ref(origin));
      ++misses;
      return Result::err(42);
    }
  };

  WorldGenTickAccess<GenContainers> access{GenContainers{}};
  const ScheduledTick routed{TickTypeId{11}, BlockPos{1, 0, 1}, 7, TickPriority::Low, 0};
  const auto added = access.schedule(routed);
  if (!added || !added.value() || access.containers().origin.count() != 1) {
    std::cerr << "routed schedule\n"; return 1;
  }

  const ScheduledTick missing{TickTypeId{12}, BlockPos{-1, 0, 5}, 7, TickPriority::Low, 0};
  const auto failed = access.schedule(missing);
  if (failed || failed.error() != 42 || access.containers().misses != 1) {
    std::cerr << "container lookup error\n"; return 1;
  }

  const auto present = access.has_scheduled(BlockPos{1, 0, 1}, TickTypeId{11});
  const auto absent = access.has_scheduled(BlockPos{-1, 0, 5}, TickTypeId{12});
  if (!present || !present.value() || absent || absent.error() != 42) {
    std::cerr << "routed membership\n"; return 1;
  }

  if (access.will_tick_this_tick(BlockPos{1, 0, 1}, TickTypeId{11}) || access.count() != 0 ||
      !access.containers_mut().origin.has_scheduled(BlockPos{1, 0, 1}, TickTypeId{11})) {
    std::cerr << "generation access constants\n"; return 1;
  }

  std::cout << "ok\n";
  return 0;
}
