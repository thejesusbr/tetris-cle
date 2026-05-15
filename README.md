# tetris-cle

Tetris in your terminal, written in C++17.

The original implementation used `ncurses`. This branch ports the rendering
and input layer to [OpenTUI](https://github.com/anomalyco/opentui)'s native
Zig core, accessed via its C ABI, and refactors the codebase into a clean
engine/view split with delta-time gameplay.

## Architecture

```
src/
├── main.cpp                # bootstrap: builds engine + view, runs the game
├── engine/
│   ├── Tetromino.{cpp,hpp} # piece shapes and rotation helper
│   ├── Field.{cpp,hpp}     # playfield grid, collision, line clearing
│   └── Engine.{cpp,hpp}    # pure gameplay logic, advanced via update(dt)
└── ui/
    └── OpenTuiView.cpp     # OpenTUI-backed frontend (drawing + input)

include/
├── opentui_c.h             # hand-written C ABI declarations
└── tetris/
    ├── Engine.hpp, GameState.hpp, Input.hpp
    └── ui/IView.hpp, OpenTuiView.hpp
```

`tetris::Engine` is the canonical source of game state. The view drives it
by:

1. translating raw key events into `tetris::Action` values and calling
   `applyInput(action)`;
2. calling `update(dtSeconds)` once per frame to advance gravity, line
   animations and scoring;
3. reading `state()` to render.

The engine has no notion of frame rate or wall-clock. Gameplay timing
(drop interval, line-flash duration) is expressed in seconds and
consumed via `dtSeconds`, so the frame-rate cap in the view loop
affects CPU usage but never game speed.

## Build

### Prerequisites

- A C++17 compiler (GCC 9+ or Clang 10+).
- CMake 3.16+.
- [Ninja](https://ninja-build.org/) (recommended; any CMake generator works).
- Git (for the OpenTUI submodule).
- Internet access on first configure — the build system will:
  - Clone the OpenTUI submodule if you forgot `--recurse-submodules`.
  - Download a portable Zig 0.15.2 toolchain into `third_party/zig/`
    if a matching system Zig isn't on `PATH`.

No system `ncurses` or other terminal libraries are required.

### Steps

```bash
git clone --recurse-submodules <repo-url> tetris-cle
cd tetris-cle
cmake -S . -B build -G Ninja
cmake --build build
./build/tetris-cle
```

If you cloned without `--recurse-submodules`, run
`git submodule update --init --recursive` once before configuring.

On the first configure, expect:

1. CMake to print a few "[download X% complete]" lines while it fetches
   Zig (~50 MB).
2. CMake to extract Zig into `third_party/zig/`.
3. The first `cmake --build` to spend extra time building `libopentui.so`
   via `zig build`. Subsequent builds are cached and fast.

The resulting binary depends only on `libopentui.so` (resolved via rpath
from `build/opentui-install/lib/<arch-os>/`) plus the C++ standard
library.

### Smoke test

The build also produces `build/tetris-opentui-smoke`. It is a tiny C++
program that links against `libopentui.so`, creates and destroys a
headless renderer, and exits 0 with a "opentui smoke ok" message. Useful
to verify the FFI chain in CI before running the full game.

## Controls

| Key      | Action                       |
| -------- | ---------------------------- |
| ← / →    | Move piece left / right      |
| ↓        | Soft drop                    |
| `z`      | Rotate                       |
| Space    | Use a special (swap current ↔ next piece) |
| `p`      | Pause                        |
| `q`      | Quit                         |

Specials are awarded at every 1000-point milestone, capped at three
charges. Each locked piece scores 25 points; clearing `n` lines at
once scores `2^n × 100`.

## Project layout for OpenTUI integration

The OpenTUI integration lives in three places:

- `third_party/opentui/` — git submodule pinned to a specific upstream
  commit of `anomalyco/opentui`.
- `cmake/BuildOpenTUI.cmake` — locates or downloads Zig, drives
  `zig build`, exposes an imported `OpenTUI::opentui` target.
- `include/opentui_c.h` — hand-written C ABI declarations. The upstream
  project does not ship a `.h` file (its primary frontend is
  TypeScript), so when bumping the submodule check `lib.zig`'s
  `export fn` list for signature drift.

OpenTUI's C ABI exposes a renderer and drawing primitives but not a
keyboard event pump (in the upstream TypeScript bindings, key parsing
happens in JS). The view layer therefore puts stdin into raw,
non-blocking mode via `termios` and parses CSI arrow sequences and
plain ASCII directly.

## License

Same as the original tetris-cle project.
