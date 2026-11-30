#include "facile/core/version.hpp"
#include "facile/renderer/draw_list.hpp"
#include "facile/renderer/renderer.hpp"
#include "facile/server/server.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

struct Arguments {
  std::int64_t seed = 1;
  std::uint64_t ticks = 0;
  std::size_t workers = 0;
  std::int32_t view_distance = 2;
  int width = 1280;
  int height = 720;
  bool offscreen = false;
};

[[nodiscard]] std::int64_t parse_i64(std::string_view text, std::int64_t fallback) {
  try {
    return std::stoll(std::string(text));
  } catch (...) {
    return fallback;
  }
}

[[nodiscard]] Arguments parse_arguments(int argc, char** argv) {
  Arguments args;
  for (int i = 1; i < argc; ++i) {
    const std::string_view key(argv[i]);
    auto next = [&]() -> std::string_view {
      return i + 1 < argc ? std::string_view(argv[++i]) : std::string_view{};
    };
    if (key == "--seed") args.seed = parse_i64(next(), args.seed);
    else if (key == "--ticks") args.ticks = static_cast<std::uint64_t>(parse_i64(next(), 0));
    else if (key == "--workers") args.workers = static_cast<std::size_t>(parse_i64(next(), 0));
    else if (key == "--view-distance") args.view_distance = static_cast<std::int32_t>(parse_i64(next(), 2));
    else if (key == "--width") args.width = static_cast<int>(parse_i64(next(), 1280));
    else if (key == "--height") args.height = static_cast<int>(parse_i64(next(), 720));
    else if (key == "--offscreen") args.offscreen = true;
    else if (key == "--help") {
      std::cout << "usage: facile_app [--seed N] [--ticks N] [--workers N] [--view-distance N]"
                   " [--width N] [--height N] [--offscreen]\n";
    }
  }
  return args;
}

} // namespace

int main(int argc, char** argv) {
  const Arguments args = parse_arguments(argc, argv);

  facile::server::IntegratedServer::Config config;
  config.seed = args.seed;
  config.max_ticks = args.ticks;
  config.worker_threads = args.workers;
  config.view_distance = args.view_distance;
  config.tick_interval = args.offscreen ? std::chrono::milliseconds(1) : std::chrono::milliseconds(50);

  facile::server::IntegratedServer server(config);
  server.start();

  if (!args.offscreen) {
    facile::renderer::Renderer::Config render_config;
    render_config.width = args.width;
    render_config.height = args.height;
    facile::renderer::Renderer renderer(render_config);
    if (!renderer.init()) {
      std::cerr << "renderer initialization failed\n";
      server.stop();
      return 2;
    }

    while (server.running()) {
      bool resized = false;
      if (!renderer.poll_events(resized)) break;
      if (resized && !renderer.recreate_swapchain()) break;

      const auto snapshot = server.latest_snapshot();
      if (snapshot) {
        std::vector<facile::renderer::ChunkView> views;
        views.reserve(snapshot->chunks.size());
        for (const auto& chunk : snapshot->chunks) {
          views.push_back(facile::renderer::ChunkView{
              chunk.x, chunk.z, chunk.hash,
              static_cast<float>(chunk.average_height)});
        }

        facile::renderer::Camera camera;
        camera.x = static_cast<float>(snapshot->player.position.x);
        camera.z = static_cast<float>(snapshot->player.position.z);
        camera.yaw = snapshot->player.yaw;
        camera.zoom = 64.0F;
        camera.view_distance = 192.0F;

        const float aspect = args.height > 0
                                 ? static_cast<float>(args.width) / static_cast<float>(args.height)
                                 : 1.0F;
        if (!renderer.render_draw_list(facile::renderer::build_draw_list(views, camera, aspect))) break;
      } else if (!renderer.render_clear(0.05F, 0.06F, 0.10F, 1.0F, false)) {
        break;
      }
    }
    renderer.shutdown();
  } else {
    while (server.running()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  server.stop();
  const auto stats = server.stats();
  const auto snapshot = server.latest_snapshot();

  std::cout << facile::core::version_string() << "\n";
  std::cout << "ticks=" << stats.ticks_executed << " jobs=" << stats.jobs_submitted
            << " snapshots=" << server.snapshots().generation() << "\n";
  if (snapshot) {
    std::cout << "snapshot_tick=" << snapshot->tick << " chunks=" << snapshot->chunks.size()
              << " state_hash=" << snapshot->state_hash << "\n";
  }
  return 0;
}
