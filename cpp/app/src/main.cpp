#include "facile/core/version.hpp"
#include "facile/renderer/draw_list.hpp"
#include "facile/renderer/renderer.hpp"
#include "facile/server/server.hpp"
#include "facile/ui/image.hpp"
#include "facile/ui/menu.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct Arguments {
  std::int64_t seed = 1;
  std::uint64_t ticks = 0;
  std::size_t workers = 0;
  std::int32_t view_distance = 2;
  int width = 1280;
  int height = 720;
  bool offscreen = false;
  bool play = false;
  std::filesystem::path assets = ".local/facile/26.3/menu";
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
    if (key == "--seed")
      args.seed = parse_i64(next(), args.seed);
    else if (key == "--ticks")
      args.ticks = static_cast<std::uint64_t>(parse_i64(next(), 0));
    else if (key == "--workers")
      args.workers = static_cast<std::size_t>(parse_i64(next(), 0));
    else if (key == "--view-distance")
      args.view_distance = static_cast<std::int32_t>(parse_i64(next(), 2));
    else if (key == "--width")
      args.width = static_cast<int>(parse_i64(next(), 1280));
    else if (key == "--height")
      args.height = static_cast<int>(parse_i64(next(), 720));
    else if (key == "--assets")
      args.assets = std::string(next());
    else if (key == "--play")
      args.play = true;
    else if (key == "--offscreen")
      args.offscreen = true;
    else if (key == "--help") {
      std::cout << "usage: facile_app [--seed N] [--ticks N] [--workers N] [--view-distance N]"
                   " [--width N] [--height N] [--assets DIR] [--play] [--offscreen]\n";
    }
  }
  return args;
}

struct FacileOptions {
  float fov_degrees = 70.0F;
  float mouse_sensitivity = 0.0025F;
};

[[nodiscard]] std::filesystem::path options_path() { return "facile_options.txt"; }

FacileOptions load_options() {
  FacileOptions out;
  std::ifstream in(options_path());
  if (!in) return out;
  std::string line;
  while (std::getline(in, line)) {
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    try {
      if (key == "fov_degrees") out.fov_degrees = std::clamp(std::stof(value), 30.0F, 110.0F);
      else if (key == "mouse_sensitivity")
        out.mouse_sensitivity = std::clamp(std::stof(value), 0.0005F, 0.01F);
    } catch (...) {
    }
  }
  return out;
}

void save_options(const FacileOptions& options) {
  std::ofstream out(options_path(), std::ios::trunc);
  if (!out) return;
  out << "fov_degrees=" << options.fov_degrees << "\n";
  out << "mouse_sensitivity=" << options.mouse_sensitivity << "\n";
}

constexpr std::uint32_t kTextureCount = 8;

[[nodiscard]] std::uint32_t texture_slot(facile::ui::MenuTexture texture) {
  using facile::ui::MenuTexture;
  switch (texture) {
  case MenuTexture::White:
    return 0;
  case MenuTexture::Panorama:
    return 1;
  case MenuTexture::PanoramaOverlay:
    return 2;
  case MenuTexture::Logo:
    return 3;
  case MenuTexture::Edition:
    return 4;
  case MenuTexture::Button:
    return 5;
  case MenuTexture::ButtonHighlighted:
    return 6;
  case MenuTexture::FontAscii:
    return 7;
  }
  return 0;
}

bool load_menu_textures(facile::renderer::Renderer& renderer, const std::filesystem::path& assets,
                        std::string& error) {
  const std::uint8_t white[4] = {255, 255, 255, 255};
  if (!renderer.upload_rgba_texture(0, white, 1, 1)) {
    error = "failed to upload the white UI texture";
    return false;
  }

  struct Spec {
    std::uint32_t slot;
    const char* file;
    bool required;
  };
  const std::array<Spec, 7> specs{{
      {texture_slot(facile::ui::MenuTexture::Panorama), "panorama0.png", true},
      {texture_slot(facile::ui::MenuTexture::PanoramaOverlay), "panorama_overlay.png", false},
      {texture_slot(facile::ui::MenuTexture::Logo), "logo.png", true},
      {texture_slot(facile::ui::MenuTexture::Edition), "edition.png", true},
      {texture_slot(facile::ui::MenuTexture::Button), "button.png", true},
      {texture_slot(facile::ui::MenuTexture::ButtonHighlighted), "button_highlighted.png", true},
      {texture_slot(facile::ui::MenuTexture::FontAscii), "font_ascii.png", true},
  }};

  for (const Spec& spec : specs) {
    facile::ui::Image image;
    const auto path = assets / spec.file;
    if (!facile::ui::load_png(path, image, &error)) {
      if (spec.required)
        return false;
      error.clear();
      continue;
    }
    if (!renderer.upload_rgba_texture(spec.slot, image.rgba.data(),
                                      static_cast<std::uint32_t>(image.width),
                                      static_cast<std::uint32_t>(image.height))) {
      error = "failed to upload UI texture '" + std::string(spec.file) + "'";
      return false;
    }
  }
  return true;
}

[[nodiscard]] facile::renderer::UiDrawList build_ui_draw_list(const facile::ui::MenuScene& scene) {
  facile::renderer::UiDrawList list;
  std::array<std::vector<std::size_t>, kTextureCount> by_slot;
  for (std::size_t i = 0; i < scene.quads.size(); ++i) {
    by_slot[texture_slot(scene.quads[i].texture)].push_back(i);
  }

  const float w = static_cast<float>(scene.width > 0 ? scene.width : 1);
  const float h = static_cast<float>(scene.height > 0 ? scene.height : 1);
  for (std::uint32_t slot = 0; slot < kTextureCount; ++slot) {
    if (by_slot[slot].empty())
      continue;
    facile::renderer::UiBatch batch;
    batch.texture_id = slot;
    batch.first_vertex = static_cast<std::uint32_t>(list.vertices.size());
    for (std::size_t index : by_slot[slot]) {
      const auto& q = scene.quads[index];
      const float x0 = q.x / w * 2.0F - 1.0F;
      const float y0 = q.y / h * 2.0F - 1.0F;
      const float x1 = (q.x + q.w) / w * 2.0F - 1.0F;
      const float y1 = (q.y + q.h) / h * 2.0F - 1.0F;
      const auto vertex = [&](float x, float y, float u, float v) {
        return facile::renderer::UiVertex{{x, y}, {u, v}, {q.r, q.g, q.b, q.a}};
      };
      list.vertices.push_back(vertex(x0, y0, q.u0, q.v0));
      list.vertices.push_back(vertex(x0, y1, q.u0, q.v1));
      list.vertices.push_back(vertex(x1, y0, q.u1, q.v0));
      list.vertices.push_back(vertex(x1, y0, q.u1, q.v0));
      list.vertices.push_back(vertex(x0, y1, q.u0, q.v1));
      list.vertices.push_back(vertex(x1, y1, q.u1, q.v1));
    }
    batch.vertex_count = static_cast<std::uint32_t>(list.vertices.size()) - batch.first_vertex;
    list.batches.push_back(batch);
  }
  return list;
}

struct WorldInput {
  bool resized = false;
  bool quit = false;
  bool escape_pressed = false;
  bool click_to_capture = false;
  bool focus_lost = false;
  bool focus_gained = false;
  bool f3_pressed = false;
  float mouse_dx = 0.0F;
  float mouse_dy = 0.0F;
};

WorldInput pump_world_events(bool captured) {
  WorldInput out;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_EVENT_QUIT) {
      out.quit = true;
    } else if (event.type == SDL_EVENT_WINDOW_RESIZED ||
               event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
      out.resized = true;
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
      out.focus_lost = true;
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
      out.focus_gained = true;
    } else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
               !event.key.repeat) {
      out.escape_pressed = true;
    } else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F3 &&
               !event.key.repeat) {
      out.f3_pressed = true;
    } else if (event.type == SDL_EVENT_MOUSE_MOTION && captured) {
      out.mouse_dx += static_cast<float>(event.motion.xrel);
      out.mouse_dy += static_cast<float>(event.motion.yrel);
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !captured &&
               event.button.button == SDL_BUTTON_LEFT) {
      out.click_to_capture = true;
    }
  }
  return out;
}

} // namespace

int main(int argc, char** argv) {
  const Arguments args = parse_arguments(argc, argv);

  if (args.offscreen) {
    facile::server::IntegratedServer::Config config;
    config.seed = args.seed;
    config.max_ticks = args.ticks;
    config.worker_threads = args.workers;
    config.view_distance = args.view_distance;
    config.tick_interval = std::chrono::milliseconds(1);
    facile::server::IntegratedServer server(config);
    server.start();
    while (server.running())
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    server.stop();
    const auto stats = server.stats();
    std::cout << facile::core::version_string() << "\n"
              << "ticks=" << stats.ticks_executed << " jobs=" << stats.jobs_submitted
              << " snapshots=" << server.snapshots().generation() << "\n";
    return 0;
  }

  facile::renderer::Renderer::Config render_config;
  render_config.width = args.width;
  render_config.height = args.height;
  facile::renderer::Renderer renderer(render_config);
  if (!renderer.init()) {
    std::cerr << "renderer initialization failed\n";
    return 2;
  }

  bool play = args.play || args.ticks > 0;
  if (!play) {
    std::string error;
    if (!load_menu_textures(renderer, args.assets, error)) {
      std::cerr << "main menu assets unavailable: " << error << "\n"
                << "run: python tools/extract_facile_menu_assets.py --verify\n";
      renderer.shutdown();
      return 3;
    }

    int hovered = -1;
    int clicked = -1;
    while (!play && clicked != 2) {
      bool resized = false;
      facile::ui::MenuScene scene = facile::ui::build_main_menu(
          static_cast<int>(renderer.width()), static_cast<int>(renderer.height()), true, hovered);
      SDL_Event event;
      while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT)
          clicked = 2;
        else if (event.type == SDL_EVENT_WINDOW_RESIZED ||
                 event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
          resized = true;
        else if (event.type == SDL_EVENT_MOUSE_MOTION)
          hovered = facile::ui::hit_test(scene, event.motion.x, event.motion.y);
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                 event.button.button == SDL_BUTTON_LEFT)
          clicked = facile::ui::hit_test(scene, event.button.x, event.button.y);
        else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)
          clicked = 2;
      }
      if (resized && !renderer.recreate_swapchain())
        break;
      if (resized) {
        scene = facile::ui::build_main_menu(static_cast<int>(renderer.width()),
                                            static_cast<int>(renderer.height()), true, hovered);
      }
      if (!renderer.render_ui(build_ui_draw_list(scene)))
        break;
      if (clicked == 1)
        play = true;
    }
    if (clicked == 2 || !renderer.initialized()) {
      renderer.shutdown();
      return 0;
    }
  }

  facile::server::IntegratedServer::Config config;
  config.seed = args.seed;
  config.max_ticks = args.ticks;
  config.worker_threads = args.workers;
  config.view_distance = args.view_distance;
  config.tick_interval = std::chrono::milliseconds(50);

  facile::server::IntegratedServer server(config);
  server.start();

  SDL_Window* window = renderer.window();
  bool captured = window != nullptr;
  bool wants_capture = captured; // Horizon regrabs on refocus after auto-release
  bool paused = false;
  bool options_open = false;
  bool show_debug = true;
  int pause_hovered = -1;
  int options_hovered = -1;
  FacileOptions options = load_options();
  float fov_degrees = options.fov_degrees;
  float mouse_sensitivity = options.mouse_sensitivity;
  if (window != nullptr)
    SDL_SetWindowRelativeMouseMode(window, captured);
  float yaw = 0.0F;
  float pitch = 0.0F;
  std::uint64_t command_seq = 0;
  bool quit = false;
  auto fps_last = std::chrono::steady_clock::now();
  std::uint32_t fps_frames = 0;
  float fps_value = 0.0F;

  while (server.running() && !quit) {
    const WorldInput input = pump_world_events(captured);
    if (input.quit) {
      quit = true;
      break;
    }
    if (input.focus_lost && captured) {
      captured = false;
      if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, false);
    }
    if (input.focus_gained && wants_capture && !captured && !paused) {
      captured = true;
      if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, true);
    }

    if (input.escape_pressed) {
      if (captured) {
        captured = false;
        wants_capture = false;
        paused = true;
        options_open = false;
        pause_hovered = -1;
        server.set_paused(true);
        if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, false);
      } else if (paused && options_open) {
        options_open = false;
        options_hovered = -1;
      } else if (paused) {
        paused = false;
        options_open = false;
        server.set_paused(false);
        pause_hovered = -1;
        captured = true;
        wants_capture = true;
        if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, true);
      } else {
        quit = true;
        break;
      }
    }

    if (paused) {
      // Pause/options menu owns mouse input; keep look/command state stable.
      float mx = 0.0F, my = 0.0F;
      SDL_GetMouseState(&mx, &my);
      if (options_open) {
        options_hovered = facile::ui::hit_test(
            facile::ui::build_options_menu(static_cast<int>(renderer.width()),
                                           static_cast<int>(renderer.height()), fov_degrees,
                                           mouse_sensitivity),
            mx, my);
        if (input.click_to_capture) {
          if (options_hovered == 10) { // FOV cycle
            fov_degrees += 10.0F;
            if (fov_degrees > 110.0F) fov_degrees = 30.0F;
          } else if (options_hovered == 11) { // sensitivity cycle
            mouse_sensitivity += 0.0005F;
            if (mouse_sensitivity > 0.01F) mouse_sensitivity = 0.0005F;
          } else if (options_hovered == 20) { // Done
            options_open = false;
            options_hovered = -1;
            save_options(FacileOptions{fov_degrees, mouse_sensitivity});
          }
        }
        // Esc handled in the main escape handler above.
      } else {
        pause_hovered = facile::ui::hit_test(
            facile::ui::build_pause_menu(static_cast<int>(renderer.width()),
                                         static_cast<int>(renderer.height())),
            mx, my);
        if (input.click_to_capture) {
          if (pause_hovered == 1) { // Back to Game
            paused = false;
            server.set_paused(false);
            pause_hovered = -1;
            captured = true;
            wants_capture = true;
            if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, true);
          } else if (pause_hovered == 2) { // Options
            options_open = true;
            options_hovered = -1;
          } else if (pause_hovered == 3) { // Quit Game
            quit = true;
            break;
          }
        }
      }
    } else if (input.click_to_capture && !captured) {
      captured = true;
      wants_capture = true;
      if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, true);
    }

    if (input.resized && !renderer.recreate_swapchain())
      break;
    if (input.f3_pressed) show_debug = !show_debug;
    ++fps_frames;
    {
      const auto now = std::chrono::steady_clock::now();
      const float elapsed = std::chrono::duration<float>(now - fps_last).count();
      if (elapsed >= 0.5F) {
        fps_value = static_cast<float>(fps_frames) / elapsed;
        fps_frames = 0;
        fps_last = now;
      }
    }

    if (captured && !paused) {
      yaw += input.mouse_dx * mouse_sensitivity;
      pitch -= input.mouse_dy * mouse_sensitivity;
      constexpr float kPitchLimit = 1.55334306F; // ~89 deg
      if (pitch > kPitchLimit) pitch = kPitchLimit;
      if (pitch < -kPitchLimit) pitch = -kPitchLimit;
    }

    int key_count = 0;
    const bool* keys = SDL_GetKeyboardState(&key_count);
    facile::server::SimCommand command;
    command.sequence = ++command_seq;
    command.input.yaw = yaw;
    command.input.pitch = pitch;
    if (captured && !paused && keys != nullptr) {
      if (SDL_SCANCODE_W < key_count && keys[SDL_SCANCODE_W]) command.input.forward += 1.0;
      if (SDL_SCANCODE_S < key_count && keys[SDL_SCANCODE_S]) command.input.forward -= 1.0;
      if (SDL_SCANCODE_D < key_count && keys[SDL_SCANCODE_D]) command.input.strafe += 1.0;
      if (SDL_SCANCODE_A < key_count && keys[SDL_SCANCODE_A]) command.input.strafe -= 1.0;
      if (SDL_SCANCODE_SPACE < key_count && keys[SDL_SCANCODE_SPACE]) command.input.jump = true;
      if (SDL_SCANCODE_LCTRL < key_count && keys[SDL_SCANCODE_LCTRL]) command.input.sprint = true;
    }
    (void)server.commands().try_push(command);

    const auto snapshot = server.latest_snapshot();
    if (snapshot) {
      std::vector<facile::renderer::ChunkView> views;
      views.reserve(snapshot->chunks.size());
      for (const auto& chunk : snapshot->chunks) {
        views.push_back(facile::renderer::ChunkView{
            chunk.x, chunk.z, chunk.hash, static_cast<float>(chunk.average_height),
            std::span<const facile::core::TerrainVertex>(chunk.mesh.data(), chunk.mesh.size())});
      }

      facile::renderer::Camera camera;
      camera.x = static_cast<float>(snapshot->player.position.x);
      camera.z = static_cast<float>(snapshot->player.position.z);
      camera.y = static_cast<float>(snapshot->player.position.y) + 1.62F;
      camera.yaw = snapshot->player.yaw;
      camera.pitch = snapshot->player.pitch;
      camera.zoom = 64.0F;
      camera.view_distance = 192.0F;
      camera.fov_y_degrees = fov_degrees;

      const float aspect = renderer.height() > 0 ? static_cast<float>(renderer.width()) /
                                                       static_cast<float>(renderer.height())
                                                 : 1.0F;
      facile::ui::MenuScene ui;
      ui.width = renderer.width();
      ui.height = renderer.height();
      if (show_debug) {
        const std::string l1 = "Facile 0.1.0  " + std::to_string(static_cast<int>(fps_value)) + " fps  tick " +
                               std::to_string(snapshot->tick);
        const std::string l2 = "xyz " + std::to_string(static_cast<int>(snapshot->player.position.x)) +
                               " " + std::to_string(static_cast<int>(snapshot->player.position.y)) +
                               " " + std::to_string(static_cast<int>(snapshot->player.position.z)) +
                               "  chunks " + std::to_string(snapshot->chunks.size());
        const char* capture_text =
            paused ? "Game paused" : (captured ? "Mouse captured (Esc to pause)" : "Click to capture mouse");
        facile::ui::detail::add_text(ui.quads, l1, 8.0F, 8.0F, true);
        facile::ui::detail::add_text(ui.quads, l2, 8.0F, 22.0F, true);
        facile::ui::detail::add_text(ui.quads, capture_text, 8.0F, 36.0F, true);
      }
      if (!paused) {
        const float cx = std::floor(static_cast<float>(ui.width) * 0.5F);
        const float cy = std::floor(static_cast<float>(ui.height) * 0.5F);
        ui.quads.push_back(facile::ui::MenuQuad{
            facile::ui::MenuTexture::White, cx - 7.0F, cy - 1.0F, 14.0F, 2.0F,
            0.0F, 0.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 0.9F});
        ui.quads.push_back(facile::ui::MenuQuad{
            facile::ui::MenuTexture::White, cx - 1.0F, cy - 7.0F, 2.0F, 14.0F,
            0.0F, 0.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 0.9F});
      }
      if (paused) {
        const auto menu = options_open
                              ? facile::ui::build_options_menu(
                                    static_cast<int>(renderer.width()),
                                    static_cast<int>(renderer.height()), fov_degrees,
                                    mouse_sensitivity, options_hovered)
                              : facile::ui::build_pause_menu(
                                    static_cast<int>(renderer.width()),
                                    static_cast<int>(renderer.height()), pause_hovered);
        ui.quads.insert(ui.quads.end(), menu.quads.begin(), menu.quads.end());
      }
      if (!renderer.render_world_ui(
              facile::renderer::build_terrain_draw_list(views, camera, aspect),
              build_ui_draw_list(ui),
              facile::renderer::camera_view_projection(camera, aspect))) {
        break;
      }
    } else if (!renderer.render_clear(0.05F, 0.06F, 0.10F, 1.0F, false)) {
      break;
    }
  }
  if (window != nullptr)
    SDL_SetWindowRelativeMouseMode(window, false);
  save_options(FacileOptions{fov_degrees, mouse_sensitivity});
  renderer.shutdown();
  server.stop();

  const auto stats = server.stats();
  const auto snapshot = server.latest_snapshot();
  std::cout << facile::core::version_string() << "\n"
            << "ticks=" << stats.ticks_executed << " jobs=" << stats.jobs_submitted
            << " snapshots=" << server.snapshots().generation() << "\n";
  if (snapshot) {
    std::cout << "snapshot_tick=" << snapshot->tick << " chunks=" << snapshot->chunks.size()
              << " state_hash=" << snapshot->state_hash << "\n";
  }
  return 0;
}
