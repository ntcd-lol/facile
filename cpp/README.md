# Facile C++ (bootstrap)

This directory contains the **Facile** C++ rewrite bootstrap, based on Horizon (Minecraft Java Edition 26.3, Rust).

## Goals

- Incremental rewrite to modern C++ (C++20 baseline).
- **Full single-player multithreading** with **one controller core** orchestrating simulation, workers, and extraction phases.
- Memory safety by construction (RAII, ownership clarity, sanitizers/static analysis), and developer convenience.

## Build

```powershell
cd cpp
cmake --preset dev
cmake --build build/dev --config Debug
ctest --test-dir build/dev -C Debug --output-on-failure
```

Or direct test executables on Windows/MSVC multi-config builds:

```powershell
.\cpp\build\dev\Debug\facile_core_tests.exe
```

## Layout

- `core/` — primitives (position, random, jmath, NBT), controller/job-system/threading primitives.
- `world/` — world/chunk scaffolding (expanding).
- `protocol/` — protocol 777 scaffolding.
- `server/` — integrated server scaffold driven by controller phases.
- `app/` — bootstrap executable.
- `tests/` — unit/smoke tests.

## Status

Bootstrap only; full Horizon parity rewrite is tracked in [`../TODO.md`](../TODO.md) and [`../docs/facile-cpp-rewrite.md`](../docs/facile-cpp-rewrite.md).
