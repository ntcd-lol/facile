# Facile C++ Rewrite: Architecture & Multithreading Plan

This document describes the target architecture for **Facile**, a C++ rewrite of [Horizon](../README.md) (Minecraft Java Edition 26.3 in Rust). It complements [`TODO.md`](../TODO.md).

## 1. Scope and constraints

- **Behavioral target:** Match vanilla 26.3 where player/network/save-visible (parity harnesses/oracles remain the reference). Internal performance optimizations are allowed when compatible.
- **Safety:** Memory-safe patterns by default (RAII, smart pointers for ownership, no unsafe manual lifetime management in application code), with sanitizers and static analysis in development/CI.
- **Convenience:** Modern C++ (C++20 baseline, C++23 where toolchains allow), clear module boundaries, reproducible builds, and good observability.
- **Migration:** Incremental, side-by-side with the existing Rust workspace until subsystems are ready to replace or interoperate.

## 2. High-level module layout (proposed)

```
cpp/
  CMakeLists.txt
  CMakePresets.json
  core/        # math (incl. Java-compat where needed), random, NBT, text, registries
  world/       # chunks, storage, regions/saves, worldgen, block/item data integration
  protocol/    # codecs, packets, connection state machines
  server/      # authoritative simulation, levels/dimensions, commands, persistence
  client/      # input, rendering, audio, UI, prediction/interpolation, local link
  platform/    # OS/window/filesystem/threading primitives abstraction
  tools/       # probes, converters, dev utilities
  tests/       # unit/integration tests, parity adapters
```

Crate-to-module mapping will be refined as code moves; initial ports should start from low-dependency crates (`horizon-core`, parts of `horizon-world`/`horizon-protocol`).

## 3. Single-player execution model today (Horizon reference)

Horizon runs single-player on an **integrated server thread**: the window acts as a client joined to that server (in-process transport), while chunk generation/lighting/meshing use worker pools. This separation is the right foundation for a fully multithreaded C++ design.

## 4. Target threading architecture: "controller core"

### 4.1 Roles

| Role | Responsibility | Notes |
|------|----------------|------|
| **Controller** | Orchestrates all other threads/queues, owns the job graph, schedules simulation ticks and render extraction, enforces budgets and ordering | Runs on a dedicated core/thread when configured; single point for coordination, not for heavy compute |
| **Simulation (server)** | Authoritative tick: entities, blocks, redstone, AI, commands, level lifecycle (Overworld/Nether/End) | May use internal parallel phases for independent work, but commits in deterministic order where vanilla requires |
| **Client/Presentation** | Input, UI, audio submission, render command building/submission | Must respect graphics API thread affinity; consumes immutable/snapshot data from sim |
| **World workers** | Chunk gen, lighting, meshing, compression, region I/O | Thread pool; controller assigns priorities (near player, visible, save) |
| **I/O & auxiliary** | Asset streaming, save flush, network/local transport, telemetry | Isolated from tick-critical paths where possible |

### 4.2 Data ownership and synchronization

- **Single-writer principle per mutable domain:** e.g. simulation owns authoritative world/entity state for a tick; workers produce artifacts (meshes, light data) handed off via queues.
- **Snapshot handoff:** At defined synchronization points, simulation publishes a read-only snapshot/view for rendering and UI (double/triple buffering or generation-indexed buffers) to avoid fine-grained locks on hot data.
- **Message passing:** Prefer bounded MPMC/SPSC queues for commands and completed jobs; locks only for coarse, low-frequency structures (with clear ordering to prevent deadlock).
- **Determinism:** Preserve vanilla-critical ordering (RNG streams, block update queues, scheduled ticks) even when computing in parallel; parallelism must not change observable outcomes.

### 4.3 Tick/frame pipeline (conceptual)

1. **Controller** begins tick `N`: collects input/events, dispatches simulation step.
2. **Simulation** processes network/local commands, runs block/entity ticks (parallel batches where safe), produces authoritative state delta.
3. **Controller** schedules derived work: chunk updates, pathfinding batches, save tasks, visibility/mesh jobs.
4. **World workers** complete jobs and publish results; **controller** integrates at safe points.
5. **Client** extracts render snapshot for tick `N` (or interpolated state), builds frame; **GPU/present** runs asynchronously as backend allows.
6. **Controller** monitors deadlines, applies backpressure (defer non-critical jobs), and advances to tick `N+1`.

### 4.3.1 Implemented vertical slice

`facile::server::IntegratedServer` now runs this pipeline for real: `pre_tick` drains a bounded
`core::MessageQueue<SimCommand>`, `simulate` submits deterministic chunk-artifact jobs to the
controller's worker pool and waits on a `JobGroup`, `post_simulate` commits artifacts in chunk order
and advances the local player/level clock, and `extract` publishes an immutable
`WorldSnapshot` through a generation-indexed `core::SnapshotBuffer`. Workers never touch
authoritative state. `facile_app --offscreen` drives the loop headlessly, and
`single_player_loop_test` verifies that worker count 1 and 4 produce the same final state hash.
The presentation thread converts the latest snapshot into a GPU-independent
`renderer::DrawList` (culled/sorted chunk quads with hash-derived colors); `Renderer::render_draw_list`
uploads those vertices and presents them through the existing Vulkan pipeline. The renderer has no
dependency on server/simulation types, so the ownership direction stays one-way.

### 4.3.2 Generated chunks (iteration 34)

`simulate` now submits real work, not placeholder hashes: `world::OverworldGenerator` derives
deterministic column heights from the ported Xoroshiro positional stream, fills a `Chunk` through
`ChunkSection`/`PalettedContainer`, and builds a surface mesh. Results are detached
`GeneratedResult` values; only `post_simulate` inserts them into the authoritative `ChunkMap` and
copies the summary (min/max/average height, mesh size/hash) into `ChunkArtifact`. Repeated ticks with
the same generation revision reuse the previous artifact, so workers stay cheap without losing the
controller's deterministic commit order. `generation_port_test` pins seed reproducibility, chunk
independence, surface layering and mesh output. `TerrainColumnDensity` now shapes those columns
with the compiled blended-noise sampler described in 4.3.5; the Y-slice surface search runs on
workers, so the controller still owns the only authoritative chunk map. The full vanilla density
graph, aquifers and features are still not ported.

### 4.3.3 Parallel port wave

A wave of independent agents ports individual Rust files into header-only C++ modules, each with
its own standalone test (`cpp/tests/*_port_test.cpp`). Targets are registered centrally in
`cpp/CMakeLists.txt` so no agent edits shared build files. The ports cover noise/density helpers,
tick structures, RNG streams, fluid/stack/item rules, protocol codecs/packets and text. Each header
is intentionally self-contained: a later consolidation pass will merge duplicated support types
(e.g. several `DensityVolume` subsets) into shared core modules once the whole wave compiles.
Generated column heights also feed `ChunkView::average_height`; `build_draw_list` uses it to tint
chunk quads without giving the renderer access to simulation state. The wave adds 36 standalone
tests; with the existing harnesses the full Debug suite is 70/70 green (`ctest --test-dir
cpp/build/dev -C Debug --output-on-failure`).

### 4.3.4 Main menu (iteration 71)

`facile_app` now opens on a real main-menu loop instead of going straight to the server thread.
`tools/extract_facile_menu_assets.py` copies the vanilla 26.3 PNGs out of the player's own jar into
the gitignored `.local/facile/26.3/menu` directory; they are local verification inputs only and are
never committed. `facile::ui::load_png` decodes them with a vendored `stb_image.h`, and
`facile::ui::build_main_menu` builds a pure scene of textured quads and buttons with vanilla
button geometry, logo/edition crops, an ASCII glyph atlas and hover highlighting. Hit testing lives
in the same pure module, so `menu_scene_test` pins layout, labels, glyph UVs and hit boxes without
touching Vulkan.

The renderer gained a second graphics pipeline for pre-multiplied alpha UI drawing: `UiVertex`
(position, UV, RGBA), per-texture descriptor sets, nearest sampler, static upload of extracted
PNGs into device-local images, and a dynamic UI vertex buffer. Batches are grouped by texture slot.
Two bugs found during visual verification are worth recording: Vulkan framebuffer coordinates use
downward-positive Y, so the scene-to-NDC conversion must not invert `y`; and
`VkBufferImageCopy::imageSubresource.layerCount` must be `1`, not `0`, or the upload silently
produces black samples. Version 26.3 ships 1x1 panorama placeholders in the jar, so the menu draws
a vanilla-coloured sky gradient with the white texture until real panorama art is available.
Clicking Singleplayer leaves the menu and starts the same controller-driven server/world loop used
by `--play`; Quit and Escape exit. Visual verification then caught a second renderer gap:
`render_draw_list` uploaded snapshot vertices but presented with the draw flag disabled, so the
world was a flat clear colour. It now submits the graphics pipeline with the uploaded draw list,
and the generated 3x3 chunk tiles are visible in the window. The full Debug suite is 71/71 green.

### 4.3.5 Real blended noise and surface search (iteration 72)

`cpp/core/include/facile/core/terrain_density.hpp` ports the complete Rust
`density/terrain_noise.rs` and `density/surface.rs` pair into the nested
`facile::core::terrain` namespace. Keeping the port separate avoids merging the incompatible
per-agent `DensityVolume`/`Result` subsets prematurely: it reuses the already-ported
`noise_perlin.hpp` through a small `Noise` adapter, then rebuilds the octave stack, blended FBM,
unary/lerp samplers and descending cell-boundary surface search with the Rust operation order.

`BlendedNoise` is seeded from `XoroshiroRandom(seed).fork_positional().from_hash_of(
"minecraft:terrain")` and compiled with the parameters in the 26.3 worldgen fixture
(`xz_scale=0.25`, `y_scale=0.125`, `xz_factor=40`, `y_factor=120`, `smear=8`). The generator turns
the oscillating density into solid-below/air-above columns and feeds the Y-slice surface search on
workers; only the controller commits the resulting chunks. `terrain_density_port_test` compares
layer frequencies, amplitudes, point samples and volume samples against
`horizon-density-parity` output bit-for-bit, and pins the Rust surface-search visit order. The
full Debug suite is 72/72 green, and both offscreen smoke runs still complete
(`ticks=60 jobs=540 snapshots=60` for four workers).

### 4.3.6 Worker meshes reach the presentation thread (iteration 73)

`facile::core::TerrainVertex` is now the neutral POD shared by world generation,
authoritative artifacts, snapshots and presentation. Workers still own generation and meshing;
the controller copies their detached `ChunkMesh` into `ChunkArtifact`, then into the immutable
`WorldSnapshot`, so the renderer never sees authoritative state. `build_terrain_draw_list` projects
those worker-generated triangles on the presentation thread with camera yaw/height, face shading
and painter ordering, replacing the flat hash-coloured chunk tiles in the app. The renderer still
receives only 2D vertices and has no world dependency. `draw_list_test` pins projection, ordering
and shading of a raised surface; the full Debug suite and both offscreen smoke runs remain green.

### 4.4 Memory and safety practices

- Use arenas/pools for per-tick and per-chunk transient allocations; return memory in bulk.
- Avoid shared mutable global state; inject contexts/services explicitly.
- Enable ASan/UBSan/TSan in debug and CI; fuzz parsers (NBT, protocol, commands) as ports mature.
- Represent IDs/handles as strong types to prevent accidental misuse across threads.

## 5. Parity and validation strategy

- Reuse vanilla oracle outputs and existing harness data formats where feasible by emitting compatible JSON/probes from C++ components.
- Build C++ probes mirroring Horizon's `*_probe`/`*_fixture` patterns so `tools/test_*_parity.py` can drive them with minimal runner changes.
- Prioritize deterministic subsystems first (core math, NBT, block/item logic, protocol codecs) to establish confidence early.

## 6. Risks and mitigations

| Risk | Mitigation |
|------|------------|
| Rewrite scope too large | Incremental milestones, strict TODO tracking, keep Rust build working |
| Threading bugs/races | Controller-mediated ownership, snapshots, TSan, stress tests |
| Vanilla parity regressions | Differential tests against oracles, preserve RNG/update order |
| Performance regressions during port | Benchmarks/profiling per milestone, optimize after correctness |
| Dependency/license drift | Pin versions, update notices, prefer permissive/well-audited libs |

## 7. Open decisions (to resolve early)

- Graphics/backend choice for C++ client (wgpu-native, Vulkan/DX12 abstraction, SDL+bgfx, etc.) and its threading model.
- ECS/component strategy (EnTT, custom, or OOP hybrids per subsystem).
- Error handling convention (`std::expected`/status objects vs exceptions at module boundaries).
- Job system implementation (custom, Taskflow, enkiTS, etc.) integrated with controller.

---
*Decisions here should be updated as prototypes validate tradeoffs.*
