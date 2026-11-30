#include "facile/server/server.hpp"

#include <utility>

namespace facile::server {

namespace {

[[nodiscard]] ChunkArtifact generate_artifact(std::int64_t seed, facile::core::ChunkPos pos,
                                              std::uint32_t revision) {
  return ChunkArtifact{pos.x, pos.z, chunk_hash(seed, pos.x, pos.z, revision), revision};
}

} // namespace

IntegratedServer::IntegratedServer(Config config)
    : config_(config),
      controller_([&] {
        facile::core::Controller::Config cc;
        cc.worker_threads = config.worker_threads;
        cc.tick_interval = config.tick_interval;
        cc.max_ticks = config.max_ticks;
        return cc;
      }()),
      commands_(config.max_pending_commands) {
  initialize_chunks();
}

IntegratedServer::~IntegratedServer() { stop(); }

void IntegratedServer::initialize_chunks() {
  const std::int32_t radius = config_.view_distance < 0 ? 0 : config_.view_distance;
  for (std::int32_t z = -radius; z <= radius; ++z) {
    for (std::int32_t x = -radius; x <= radius; ++x) {
      loaded_chunks_.emplace_back(x, z);
      overworld_.chunks().get_or_create(facile::core::ChunkPos{x, z});
    }
  }
}

void IntegratedServer::start() {
  bool expected = false;
  if (!started_.compare_exchange_strong(expected, true)) return;

  facile::core::Controller::TickPhases phases;

  phases.pre_tick = [this](std::uint64_t /*tick*/, facile::core::Controller& /*controller*/) {
    commands_.drain([this](SimCommand command) {
      if (command.sequence < last_command_sequence_) return;
      last_command_sequence_ = command.sequence;
      input_ = command.input;
      ++commands_drained_;
    });
    pending_artifacts_.clear();
  };

  phases.simulate = [this](std::uint64_t tick, facile::core::Controller& controller) {
    // Workers only produce detached artifacts. Authoritative state is untouched
    // until post_simulate commits results in deterministic chunk order.
    const std::uint32_t revision = static_cast<std::uint32_t>(tick / 4U);
    auto group = std::make_shared<facile::core::JobGroup>();
    pending_artifacts_.reserve(loaded_chunks_.size());
    for (const facile::core::ChunkPos pos : loaded_chunks_) {
      auto result = std::make_shared<ChunkArtifact>();
      controller.submit_tracked(group, [seed = config_.seed, pos, revision, result] {
        *result = generate_artifact(seed, pos, revision);
      });
      pending_artifacts_.push_back(PendingArtifact{pos, std::move(result)});
    }
    group->wait();
  };

  phases.post_simulate = [this](std::uint64_t /*tick*/, facile::core::Controller& /*controller*/) {
    // The level tick remains the authoritative world-clock hook; parallel work
    // above is committed before any level systems advance.
    overworld_.tick();

    std::vector<ChunkArtifact> committed;
    committed.reserve(pending_artifacts_.size());
    for (const PendingArtifact& pending : pending_artifacts_) {
      committed.push_back(*pending.result);
    }
    committed_artifacts_ = std::move(committed);

    const double dt = std::chrono::duration<double>(config_.tick_interval).count();
    player_.apply(input_, dt);
    game_time_ += dt;

    std::uint64_t hash = player_.hash();
    for (const ChunkArtifact& artifact : committed_artifacts_) {
      hash = detail::mix64(hash, artifact.hash);
      hash = detail::mix64(hash, static_cast<std::uint64_t>(artifact.revision));
    }
    state_hash_.store(hash, std::memory_order_release);
  };

  phases.extract = [this](std::uint64_t tick, facile::core::Controller& /*controller*/) {
    WorldSnapshot snapshot;
    snapshot.tick = tick + 1;
    snapshot.game_time = game_time_;
    snapshot.player = player_.pose();
    snapshot.chunks.reserve(committed_artifacts_.size());
    for (const ChunkArtifact& artifact : committed_artifacts_) {
      snapshot.chunks.push_back(
          ChunkSnapshot{artifact.x, artifact.z, artifact.hash, artifact.revision});
    }
    snapshot.state_hash = state_hash_.load(std::memory_order_acquire);
    snapshots_.publish(std::move(snapshot));
  };

  controller_.start_phased(std::move(phases));
}

void IntegratedServer::stop() {
  controller_.stop();
  started_.store(false, std::memory_order_release);
}

} // namespace facile::server
