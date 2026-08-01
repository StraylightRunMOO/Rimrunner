# Rimrunner

A 3D canyon-running chase shooter in C11. Fly a little inverted-Y ship down an
endless procedurally generated canyon. **Stay below the rim** — poke above it
and SAM sites on the plateau lock on and shoot you down (the canyon is cover,
Top Gun: Maverick style). Two modes:

- **CHASE** — runner vs seeker. The seeker hunts, the runner survives. Kills
  and forced crashes score points and *switch roles*. First to 500.
- **WAVE ASSAULT** — solo survival against escalating waves of drones, a 3D
  take on the Space Invaders / Raiden lineage.
- (**ATTRACT** — the two bots fight it out while you watch.)

Bots fly both roles today; the sim layer is deterministic and headless-capable
by design, so networked multiplayer can come later.

![screenshot](docs/screenshot.png)

## Building (Windows)

Requires MinGW-w64 (e.g. [WinLibs](https://winlibs.com/) UCRT via
`winget install BrechtSanders.WinLibs.POSIX.UCRT`), which bundles GCC, CMake
and Ninja. Then:

```bash
cmake --preset win-mingw-release
cmake --build --preset win-mingw-release
./build/win-mingw-release/src/rimrunner.exe
```

Tests: `ctest --preset win-mingw-release`

Linux: `cmake --preset linux-gcc-release` (X11 + OpenGL dev packages needed).
Sanitizer runs: `cmake --preset linux-clang-asan` — ASan+UBSan on project code
(MinGW GCC supports neither; use Linux/clang for sanitizer passes).
Cross-compiling a Windows binary from Linux: `cmake --preset linux-mingw-cross`.

All dependencies arrive via FetchContent pinned to exact releases — no
submodules, no vendored copies, no system packages:

| Library | Version | Role |
|---|---|---|
| [lagrange](https://github.com/kevinfling/lagrange) | v1.5.0 | physics world, entities, vec/quat/mat math |
| [memento](https://github.com/StraylightRunMOO/memento) | v2.2.1 | allocator (thread heaps, arenas — also powers suspenders) |
| [suspenders.h](https://github.com/StraylightRunMOO/suspenders.h) | v1.1.0 | coroutines; background terrain-chunk builds |
| [sokol](https://github.com/floooh/sokol) | pinned commit | app/gfx/glue/time + sokol_imgui (GL 3.3 core backend) |
| [cimgui](https://github.com/cimgui/cimgui) | 1.92.9 | C bindings for Dear ImGui (HUD, menus, tuning) |
| [greatest](https://github.com/silentbicycle/greatest) | v1.5.0 | test framework |

First configure needs network access. If CMake's download step fails with a
TLS trust error (WinLibs ships a curl with no CA anchors), the build borrows
Git for Windows' CA bundle automatically; see `cmake/Dependencies.cmake`.

## Controls

Mouse steers (virtual stick: X = roll, Y = pitch) · `W/S` throttle ·
`A/D` rudder · `SPACE`/LMB fire · `SHIFT` boost · `ESC` pause ·
`F1` live tuning window (every gameplay constant on sliders).

## Architecture

```
src/
  rr_common.h      C11 utils: deterministic RNG, hashes, clamps
  rr_math.h        mat4 camera math + value noise/fbm (tops up lagrange)
  rr_tune.[ch]     every gameplay constant, editable live via F1
  rr_canyon.[ch]   procedural canyon: pure functions of (seed, x, z)
  rr_ship.[ch]     arcade flight model over lagrange bodies
  rr_combat.[ch]   guns, SAM lock state machine, pro-nav missiles, events
  rr_bots.[ch]     runner/seeker/wave-enemy pilots (same input API as humans)
  rr_game.[ch]     modes, scoring, role switching, wave director
  rr_jobs.[ch]     suspenders scheduler thread; async chunk meshing
  rr_render.[ch]   sokol_gfx: terrain streaming, meshes, particles, sky
  rr_hud.[ch]      cimgui HUD/menus/pause/results/tuning
  main.c           sokol_app loop: input, fixed 120 Hz stepping, lifecycle
  platform/        the two implementation TUs (deps, sokol+cimgui bridge)
tests/             one greatest.h suite per subsystem, all headless (CTest)
```

Design rules that keep it testable:

- **Sim never touches rendering.** `rr_game` and below compile into `rr_sim`,
  a static library with no sokol/imgui includes; every suite links it and
  runs headless. The renderer only *reads* game state.
- **The canyon is a pure function** of `(seed, x, z)` — collision, AI probes,
  SAM exposure and the render mesh all sample the same analytic heightfield,
  so the mesh *is* the collision (a test asserts this).
- **Fixed 120 Hz step, deterministic RNG.** Same seed + same inputs = same
  match (also under test) — groundwork for lockstep netcode.
- **Shaders are hand-written GLSL 330** described directly to sokol_gfx — no
  sokol-shdc code generation step, one less toolchain dependency.
- **Memory**: fixed pools for projectiles/missiles/particles; terrain chunk
  buffers are preallocated per slot and filled by jobs — the render loop
  does no per-frame heap allocation.

## Upstream findings (pinned workarounds in-tree)

1. **suspenders.h v1.1.0 heap corruption on MinGW** — `suspenders_init()`
   allocates `s_workers` with `_aligned_malloc` whenever `_WIN32`, but the
   three matching frees are gated on `_MSC_VER`, so MinGW builds call plain
   `free()` on aligned memory → `0xc0000374` in `suspenders_shutdown()`.
   Patched at fetch time by `cmake/patches/patch_suspenders.cmake` (flips the
   gates to `_WIN32`). Worth an upstream PR.
2. **suspenders.h spawn is not actually foreign-thread-safe** — the README
   lists `suspenders_spawn` as a thread-safe entry point, but
   `suspenders_initialized` is `_Thread_local`, so spawning from a thread
   that didn't run `suspenders_init()` fails with `SUSPENDERS_NOTINIT`.
   `rr_jobs` therefore hands work over via its own SPSC ring; the keeper
   coroutine drains it on the scheduler thread. (Also note:
   `suspenders_shutdown()` calls `memento_shutdown()` — tear jobs down last.)
3. **lagrange v1.5.0 `lg_mat4_rotation` returns the transpose** of the
   standard rotation matrix (for a +Z rotation its column 0 is
   `(cos, -sin, 0)`), and `camera.h` contains placeholder pseudo-code that
   doesn't compile. Rimrunner builds its own quat→mat4 (`rr_mat4_from_quat`)
   and camera matrices in `rr_math.h`, and skips `camera.h` entirely.

## Roadmap

- Sound (sokol_audio; everything procedural, keeping the asset-free rule)
- Multiplayer chase — the sim is already deterministic/headless; likely a Go
  relay like Asteroid Salvage's, or lockstep over UDP
- Runner/seeker balance passes and more wave-mode enemy types (turrets, boss)
- macOS backend (Metal via sokol-shdc, or ANGLE)
