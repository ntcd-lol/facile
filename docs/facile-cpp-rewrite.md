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
