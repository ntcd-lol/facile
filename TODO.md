# Facile (Horizon → C++) Rewrite - Master TODO

> **Project:** Facile — Minecraft Java Edition 26.3 reimplementation in **C++** (based on [Horizon](README.md), a Rust rewrite).  
> **Goal:** Progressive, verifiable rewrite from Rust to modern C++ with **full multithreading in single-player** (controller-core architecture), strong **memory safety**, and developer/player **convenience**.  
> **Status:** Planning / bootstrap phase. This TODO is the living source of truth for the rewrite.

## 0. Guiding principles

- [ ] **Parity-first where it matters:** Vanilla 26.3 behavior is the spec for gameplay/network/save compatibility (see `CONTRIBUTING.md`, parity harnesses). Performance/internal architecture may differ if player-observable behavior remains compatible.
- [ ] **Memory safety by construction:** Prefer RAII, value types, `std::unique_ptr`/`std::shared_ptr` only where ownership requires it, `std::span`/string views for non-owning access, bounds-checked access in debug paths, sanitizers (ASan/UBSan/TSan) in CI, and no raw owning pointers.
- [ ] **Convenience:** Clear module boundaries, reproducible builds (CMake presets), fast incremental dev workflow, good diagnostics/logging, and documented run/test commands.
- [ ] **Incremental migration:** Do not big-bang replace Horizon. Stand up `facile_cpp/` (or equivalent) alongside Rust, port subsystems in dependency order, and validate with existing parity oracles/harnesses where possible.
- [ ] **Thread safety explicit:** Document ownership, synchronization primitives, and data-flow between threads for every shared structure; avoid data races by design (message passing / job graphs preferred over ad-hoc locking).

## 1. Immediate bootstrap (critical)

- [x] Create dynamic loop for rewrite tracking (`/loop` command session). *(process)*
- [x] **Commit this plan** and any initial scaffolding as a critical checkpoint. *(commit `d2263a0e7b`)*
- [x] Create C++ workspace scaffold:
  - [x] `cpp/CMakeLists.txt` with C++20 baseline, compiler warnings, sanitizers option, and presets (`CMakePresets.json`).
  - [x] Initial directory layout started: `cpp/core/`, `cpp/app/`, `cpp/tests/`, plus scaffold modules `cpp/world/`, `cpp/protocol/`, `cpp/server/`, `cpp/platform/`, and `cpp/client/`.
  - [ ] Third-party strategy: vendored/fetch (fmt, spdlog, glm, EnTT or custom ECS, asio or networking lib, etc.) pinned and audited; document licenses in `THIRD_PARTY_NOTICES.md` updates when added.
  - [x] Minimal "hello world" executable + unit test target to prove toolchain (MSVC/VS2022 build verified locally).
- [ ] Establish coding standards: `.clang-format`, `.clang-tidy`, naming conventions, error-handling policy (exceptions vs `expected`), and module ownership docs.
- [ ] CI/build scripts for C++ targets (Windows/Linux/macOS as applicable) without breaking existing Rust workflows.

## 2. Architecture & multithreading (single-player) — design targets

**Current Horizon model (reference):** single-player runs an integrated server thread and the window/client joins it (see `docs/server-levels.md`, `crates/horizon-client/src/game/integrated.rs`). Chunk generation/lighting/meshing already use worker pools (`streaming`).

**Target: full multithreading with one controller core**

- [x] **Controller core (orchestrator) prototype:** Dedicated controller thread with tick scheduling and worker-pool dispatch implemented in `cpp/core` (`Controller`, `JobQueue`, `WorkerPool`) as a bootstrap for "one core acting as a controller".
  - [x] Frame/tick scheduling loop (fixed interval, max ticks support) and basic stats.
  - [x] Background job dispatch to worker threads from controller ticks.
  - [x] Bootstrap phase hooks (`pre_tick/simulate/post_simulate/extract`) and tracked-job barrier primitive (`JobGroup`) for tick-phase synchronization.
  - [x] Initial backpressure/budget telemetry hooks: `max_pending_jobs`, `try_submit_job`/`try_submit`, jobs rejected count, last/max tick microseconds, pending jobs stat.
  - [ ] Priority queues, richer cross-subsystem coordination, and fuller budgeting/watchdog telemetry.
- [ ] **Thread roles (single-player integrated):**
  - [ ] Controller/orchestrator thread.
  - [ ] Simulation/server tick thread(s): authoritative game logic, entity/block ticks, level management (Overworld/Nether/End) with safe level swapping/parking semantics.
  - [ ] Client/presentation thread: window, input sampling, render command submission (API thread constraints respected per graphics backend).
  - [ ] Chunk/world workers: generation, lighting, meshing, region I/O (thread pool, work-stealing where beneficial).
  - [ ] Networking/IPC thread (even for integrated server, keep transport abstraction clean for future multiplayer parity).
  - [ ] Audio/misc background workers as needed.
- [ ] **Data flow & synchronization:**
  - [ ] Double/triple-buffered snapshots or immutable tick outputs for render readback (no render thread mutating sim state).
  - [ ] Lock-free queues/channels for commands/events between controller, sim, and workers.
  - [ ] Explicit ownership maps: which thread mutates chunks/entities/components; read-only views for parallel systems.
  - [ ] Deterministic tick ordering where vanilla requires it (RNG draw order, block update order) even under parallel execution.
- [ ] **Performance/optimization goals:**
  - [ ] Parallelize independent chunk column work, entity AI batches (where safe), and meshing/light propagation.
  - [ ] Minimize allocations in hot paths (arena/pool allocators, reuse buffers).
  - [ ] Profile-guided hotspots (tracy/optick or platform profilers) and frame/tick budgets.
- [ ] **Safety constraints:** No data races (TSan clean), bounded queues, graceful shutdown/join ordering, and watchdog for deadlocks in debug builds. **(vertical slice)** — bounded command queue, immutable snapshot handoff and deterministic worker-commit test are in place; TSan/watchdog still TODO.

## 3. Subsystem rewrite roadmap (high level)

- [ ] **Core primitives:** math (Java-compat where parity requires: `jmath` equivalents), positions, random, NBT/SNBT, registry IDs, text/components. **(geometry + NBT)** — ported `traverse_blocks`, `TraversalResult`, quantized trig sine table, `Vec3`/`AABB` helpers, `sweep_intersected_blocks` with `Aabb::clip` and ordered block-box iteration, plus `VoxelShape` (cube/range/face/join, identity cache), movement/step-up helpers, bounded `MessageQueue`, generation-indexed `SnapshotBuffer`, and a controller-driven single-player vertical slice with 33/33 tests green. **NBT subsystem fully ported from `horizon-world/src/nbt.rs`:** Java modified UTF-8 (with WTF-8 lossless unpaired surrogates), `Limits` (default/tables/saved/templates) byte/node/depth accounting, file and network roots, 26.3 mixed-list wrappers, disk NaN canonicalization vs network bit preservation, negative-zero read normalization, duplicate-key last-wins, truncated/negative-length rejection, `compare_nbt` multiset semantics, and the SNBT (TagParser) subset with typed arrays, suffixes, trailing commas and the 512 nesting bound.
- [ ] **World/storage:** region/anvil format, chunk/paletted storage, block states, block entities, datafix hooks (as needed), save/load. **(bootstrap started)** — added `ChunkSection`/`Chunk` (section storage backed by ported `PalettedContainer`), thread-safe `ChunkMap` (shared_mutex), `Level` scaffold, and **`PackedStorage` ported from horizon-core** (padded 64-bit words, checked reads/writes, fill/unpack, `ceil_log2`/`storage_len`) and core **`PalettedContainer`** ported (Single/List/Global palettes, vanilla bit-width thresholds, resize/onResize re-add, get/set/unpack); controller-driven parallel chunk access test passing. **Region codecs and Anvil container ported (`horizon-world/src/compression.rs`, `region.rs`):** self-contained DEFLATE inflate (stored/fixed/dynamic Huffman), zlib and gzip envelopes with adler32/crc32 verification and multi-member gzip, stored-block encoders that Java reads, output caps; `ChunkRecord` (NBT ↔ compressed), `RegionFile` open/read/write/clear/chunks with sector allocation/free, external `c.c.X.Z.mcc` records, atomic non-overwriting export via a temporary file and hard link, and `region_position_from_path`. LZ4 region compression (id 4) is declared and reports a clear error; Java `LZ4BlockInputStream` interop still TODO. Full packed/parity `PalettedContainer` extras still TODO. **World save layer ported (`facile/world/level_save.*`, `facile::world::save`, 84/84 fast tests):** `level.dat` read/write with `DataVersion=5023`/`Version`, `version_history`, `ServerBrands`, `spawn`, `difficulty_settings`, `allowCommands`, `WasModded`, `DataPacks`, `enabled_features`, legacy key removal, `restore_level_dat`, `.dat_old` fallback + `restore_level_data_from_old`, `read_level_dat`; gzip `.dat` IO `read_dat`/`write_dat`/`write_dat_durable`/`write_durable` with `<name>_new`+`.dat_old`, fsync + folder sync; `SavedDataStorage` (`data/minecraft/*.dat`: weather, world_clocks, world_gen_settings, game_rules); `session.lock` `SessionLock` (exclusive byte-range lock, UTF-16BE snowman, `is_locked`); 58-name game-rule table + int-rule set + `max_minecart_speed` feature flag; `WorldPreset`/`WorldGen` + `write_world_gen_settings[_with]` (normal/flat/large_biomes/amplified/single_biome_surface/debug, classic flat layers, dimensions, single-biome); `dimension_dir`; `PlayerDataStorage` `players/data/<uuid>.dat` + `.dat_old` + corrupted backup; `Uuid` text/int-array, `random_uuid` (SplitMix64, v4), `insecure_uuid`, offline `ensure_player_uuid`; full player compound read/write (`Pos`/`Rotation`/`Motion`, health, food, XP, `active_effects` incl. hidden/unsigned-byte amplifier, `Inventory` slots + `equipment`, legacy armor -106/150, `EnderItems`, `recipeBook`, `abilities`, `Dimension`, `respawn`, `LastDeathLocation`, `RootVehicle`, impulse-grace/fall-particles, `playerGameType`, `previousPlayerGameType`, `FallFlying`, `seenCredits`, `post_effects`, always-saved `LivingEntity`/`ServerPlayer` defaults, unknown-field preservation `player_extra`, `singleplayer_file`); item NBT subset `ItemStack.CODEC` (id `minecraft:` default + identifier validation, `count`/`Count` 1..99 -> 1, `minecraft:damage`, `minecraft:air` rejection, unknown components preserved, slot lists); `write`/`write_without_player`/`write_upload`/`write_player`; difficulty names; `kMinecraftDataVersion` corrected 2630 -> 5023. Chunk datafix, item component decoding (`item_data`), recipes, effects deep logic, recipe-giving, `Persistent` chunk streaming and `upgrade_older_world` still TODO.
- [ ] **Worldgen:** noise, density, biomes, features, structures/carvers — port with oracle comparisons against vanilla/Horizon outputs.
- [ ] **Protocol/network:** codec/framing/encryption, packet definitions for 26.3 (777), client/server handshake/play flows.
- [ ] **Simulation:** entities, physics/collisions, items/inventory/containers, crafting, commands, redstone/block ticks, mobs/AI, combat, dimensions/portals.
- [ ] **Rendering/client:** resource loading, models/atlas, chunk mesher, lighting, GPU backend abstraction, UI/HUD/screens, input/controllers, audio. **(bootstrap + main menu)** — Vulkan 1.2 + SDL3 renderer with swapchain, render pass, real graphics and UI pipelines, embedded SPIR-V shaders, dynamic vertex buffers, resize/recreate, `facile_renderer_demo`, and a vanilla-textured main menu (logo, edition, buttons, ASCII font, hover/click, Singleplayer transition). Resource/model loading, chunk meshing, lighting, in-world HUD and audio remain TODO.
- [ ] **Platform/launcher integration:** options, paths, telemetry hooks (opt-in), mod/content interfaces (future), packaging.
- [ ] **Parity & testing:** adapter layer to reuse/compare with Horizon's Java oracles and Rust probes where possible; new C++ probes/harnesses mirroring `tools/test_*_parity.py` patterns.

## 4. Memory safety & convenience checklist (ongoing)

- [ ] RAII everywhere; no manual `new`/`delete` in app code (factory helpers returning smart pointers/values).
- [ ] Use `std::optional`, `std::variant`, `std::expected` (or equivalent) for fallible operations.
- [ ] Strong types/IDs for handles (entity, block pos, chunk coords) to prevent mixups.
- [ ] Static analysis (`clang-tidy`, cppcheck where useful) and warnings-as-errors in CI.
- [ ] Runtime sanitizers in debug/CI builds (ASan, UBSan, TSan).
- [ ] Clear documentation for lifetime/ownership of GPU resources, world data, and cross-thread messages.

## 5. Cleanup / "remove junk"

- [ ] Audit for generated/build artifacts accidentally tracked (none obvious now; keep `.gitignore` comprehensive for C++: `build/`, `cmake-build-*`, `compile_commands.json` if generated, etc.).
- [ ] Identify dead/obsolete scripts or duplicated configs only after confirming they are unused (do **not** delete unfamiliar user work).
- [ ] Consolidate duplicate docs/plans if created during rewrite; keep one canonical TODO/roadmap for Facile.
- [ ] Remove temporary experiment files created during this effort (if any) before final commits.

## 6. Commit & process discipline

- [ ] Make small, reviewable commits with clear messages for each critical milestone (plan, scaffold, subsystem ports, threading changes).
- [ ] Run relevant format/lint/build/test checks before committing C++ changes (define `pr_ready` equivalent for `cpp/`).
- [ ] Keep Rust codebase buildable unless an explicit migration cutover is agreed and documented.
- [ ] Record major decisions in `docs/facile-cpp-rewrite.md` (architecture, threading model, tradeoffs).

## 7. Near-term execution queue (next iterations)

1. ~~Commit TODO + architecture plan doc.~~ ✅
2. ~~Add `cpp/` scaffold (CMake, core lib, app stub, tests, clang-format/tidy).~~ ✅ (clang-tidy config pending)
3. ~~Implement controller/job-system prototype and thread model proof-of-concept (no gameplay yet).~~ ✅ (bootstrap in `cpp/core`)
4. Port `horizon-core`-equivalent primitives (math/random/pos/nbt) with unit tests. **(in progress)** - added positions, `LegacyRandom` closer to Rust parity, **`XoroshiroRandom` + `XoroshiroPositionalRandom` ported**, **RFC1321 `Md5` + `seed_from_hash` ported**, and `jmath` basics with tests. **NBT is now a full port** (binary file/network IO, limits, modified UTF-8, mixed lists, SNBT, `compare_nbt`, plus a dedicated `nbt_port` test target). **`WorldgenRandom` ported** (wrapped/plain, seed helpers, worldgen bit sampling, `slime_chunk_random`). Compression and the region/anvil layer on top of NBT are now ported (see World/storage); next are save/load (`level.dat`, playerdata) and the item stack layer.
5. Define interop boundary for parity data/oracles.
6. ~~Create a runnable Vulkan + SDL3 renderer with a real pipeline and smoke test.~~ ✅ (`facile_renderer_demo`, embedded SPIR-V triangle, `renderer_pipeline` test)
7. ~~Port `horizon-core` geometry sweep/traversal primitives with tests.~~ ✅ (`sweep.hpp`, `traversal.hpp`, `sweep_port`, `traversal_port`)
8. ~~Port `horizon-core` `VoxelShape` subsystem and movement helpers with tests.~~ ✅ (`shape.hpp`, `movement.hpp`, `shape_port`; 29/29 CTest green)
9. ~~Implement the controller-core single-player vertical slice (input → workers → deterministic commit → snapshots).~~ ✅ (`snapshot.hpp`, `message_queue.hpp`, `simulation.hpp`, phased `IntegratedServer`, `facile_app --offscreen`, `single_player_loop`; 32/32 CTest green)
10. ~~Connect snapshots to the Vulkan presentation path with a pure draw-list builder.~~ ✅ (`draw_list.hpp`, `Renderer::render_draw_list`, GPU smoke run of `facile_app`; 33/33 CTest green)
11. ~~Generate real chunks on controller-scheduled workers and publish their summaries through immutable snapshots.~~ ✅ (`generation.hpp`: deterministic overworld columns + surface mesh; `ChunkMap::put`, generated chunks committed on the controller, height/mesh fields in `ChunkArtifact`/`ChunkSnapshot`, `generation_port`; commit `1ce11c2d71`; 34/34 CTest green)
12. ~~**Parallel port wave:** 36 sub-agents each ported one Rust file from `horizon-core`, `horizon-world`, `horizon-protocol` or `horizon-items` into a header-only C++ module plus a standalone test. Parent session registered all targets, resolved MSVC C++20 issues and Rust-equivalent expectations.~~ ✅ (70/70 CTest green; generated heights now tint presentation draw lists). Consolidation/parity work remains below.
13. ~~**Reach the vanilla 26.3 main menu in the C++ app.**~~ ✅ (extracted Mojang PNGs into ignored `.local/facile/26.3/menu`, PNG loader, pure `MenuScene` builder/hit-test, blended UI pipeline, textured UI batches, hover/click, Singleplayer starts the controller-driven server and world loop; `menu_scene` test; screenshot verified; 71/71 CTest green)
14. ~~**Draw generated chunks after leaving the main menu.**~~ ✅ (`render_draw_list` now submits the uploaded draw list through the graphics pipeline; 3x3 generated chunk tiles are visible in the single-player window; 71/71 CTest green)
15. ~~**Port and wire real blended-noise density + surface search into worldgen.**~~ ✅ (`terrain_density.hpp` ports Rust `density/terrain_noise.rs` and `density/surface.rs`; `OverworldGenerator` compiles the vanilla `base_3d_noise` parameters from a `minecraft:terrain` Xoroshiro stream and resolves column heights through the Y-slice surface search on workers; `terrain_density_port_test` pins Rust-oracle bit patterns and the descending visit order; 72/72 CTest green)
16. ~~**Publish worker-generated surface meshes through immutable snapshots and render them.**~~ ✅ (`TerrainVertex` neutral POD; `ChunkArtifact`/`ChunkSnapshot` carry worker meshes; `build_terrain_draw_list` projects, shades and painter-sorts triangles on the presentation thread without a renderer→world dependency; `draw_list_test` extended; 72/72 CTest green)
17. ~~**Port a large deterministic renderer/data slice from Horizon Rust to C++ with tests.**~~ ✅ (25 subagents ported CPU/deterministic parity modules: linear blend, hdr_light contract, frame/output policy, native_post, camera, fog, weather, world border, render chunk/map, mesher sides, light, block entity model, item render, particle state, bidi/font layout, UI/widget/HUD/screen/settings layout, atlas/mipmap/sprite layout, resource-pack/model/block-state facts, streaming bounded, cull/occlusion, stars/end sky/clouds, shader-pack runtime subset; registered CTest targets pass in Debug build)
18. ~~**Add basic mouse/keyboard capture and movement input to the single-player window.**~~ ✅ (SDL3 relative mouse capture, Esc release/click recapture, focus-loss regrab, WASD/Space sent as authoritative SimCommands with yaw/pitch; in-world HUD shows capture hint)
19. ~~**Add perspective 3D terrain projection with pitch and near-plane clipping.**~~ ✅ (CPU perspective projection in `build_terrain_draw_list`, camera pitch/FOV/eye height, near-plane clipping, updated draw_list test)
20. ~~**Move terrain rendering to GPU.**~~ ✅ (3D world-space `DrawVertex`, GLSL vertex shader MVP push constant, Vulkan depth buffer/render-pass/pipeline depth test, CPU only does chunk cull+face shading; top-down debug draw uses identity MVP)
21. ~~**Add in-game pause menu.**~~ ✅ (Esc in captured play opens pause overlay with Back to Game/Quit Game, focus-loss regrab respects pause, HUD indicates pause state; controller/IntegratedServer pause ticks while menu is open)
22. ~~**Add basic in-game options menu.**~~ ✅ (Pause menu Options opens simple FOV/Sensitivity controls with Done/Esc back; values applied to camera/sensitivity live; persisted to `facile_options.txt`)
23. ~~**Add F3 debug overlay toggle and FPS counter.**~~ ✅ (F3 toggles debug HUD; shows FPS, tick, xyz, chunk count, capture/pause hint)
24. ~~**Consolidate the remaining duplicated density/volume support headers** into shared core modules~~ ✅ (density helper consolidation complete from prior wave); remaining parity probes for full vanilla density graph, audio, full networking, save/load, GPU lighting/shadows/chunk meshing, full options/keybind screens, and windowed interaction parity remain TODO.

---
*This is an AI-assisted rewrite plan. Validate each milestone against Horizon's behavior and project constraints before relying on it for releases.*
