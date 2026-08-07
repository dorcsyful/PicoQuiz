# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is
 
`piconsole` is a tiny handheld game console: a C engine with a stable binary
ABI (`abi.h`) that lets single-file game "cartridges" (`games/*.c`) be built
and loaded independently of the engine. The same `engine/core` code runs
unmodified on two real targets (SDL2 desktop, RP2350 hardware) plus a third
headless target used only for automated validation (`tools/runner.c`).

A separate piece, `agent.py`, drives the Claude Code CLI to *generate* new
cartridges from a text prompt, validating each candidate against
`tools/runner.c` before accepting it.

## Build & run

Desktop build (SDL2 host, requires `SDL2` dev package):
```
cmake -B build-linux -S .
cmake --build build-linux
```
Run the host, which scans `build/*.so` for cartridges and shows a menu:
```
./build-linux/engine/platform/linux/host
```
Run one cartridge directly, skipping the menu:
```
./build-linux/engine/platform/linux/host build/snake.so
```

Build a single cartridge into `build/*.so` by hand (this is exactly what
`agent.py`'s `save()` does):
```
cc -I. -shared -fPIC games/<name>.c -o build/<name>.so
```

RP2350 hardware build (targets the Waveshare Pico-LCD-1.3, a 240x240 ST7789VW
panel + joystick/buttons board for the Pico 2):
```
cmake -B build-pico -S . -DTARGET_PICO=ON -DPICO_BOARD=pico2 -DPICO_SDK_PATH=$PICO_SDK_PATH
cmake --build build-pico
```
`-DPICO_BOARD=pico2` is required — without it the SDK silently defaults to
`pico` (RP2040) and picks the wrong compiler/platform. Root `CMakeLists.txt`
deliberately makes no `project()` call before the `TARGET_PICO` branch: CMake
only honors a `CMAKE_TOOLCHAIN_FILE` set by `pico_sdk_import.cmake` (which
redirects to `arm-none-eabi-gcc`) if it happens before the *first* `project()`
call in this file — even a language-less one — otherwise it silently falls
back to the host compiler and fails deep inside `pico-sdk`'s boot_stage2
assembly with confusing `as` errors. Produces
`build-pico/engine/platform/rp2350/console.uf2`, flashable by holding BOOTSEL
and copying it to the Pico's mass-storage drive.

## Validating a cartridge (the test suite)

There is no unit-test framework; correctness is checked by compiling a
cartridge against `tools/runner.c` under ASan/UBSan and fuzzing it with
pseudo-random input for N frames:
```
cc -I. -Iengine/core \
   -fsanitize=address,undefined -fno-sanitize-recover=all \
   -fno-omit-frame-pointer -g -O1 \
   tools/runner.c games/<name>.c \
   engine/core/draw.c engine/core/input.c engine/core/glcdfont.c \
   -o /tmp/val
ASAN_OPTIONS=detect_leaks=0 /tmp/val <seed> <frames>   # e.g. 1 6000
```
This is a fake third platform: it reuses `engine/core` unchanged and supplies
a fake clock/RNG/log, then drives `get_game()`'s `init`/`update`/`draw` for
`frames` ticks with deterministic pseudo-random button input (see `fuzz()` in
`tools/runner.c`). It proves the cartridge is ABI-conformant and crash/UB-free
— not that the game is fun or its logic is correct. Prints `PASS ...` (exit
0) or `FAIL <reason>` (exit 2), or aborts via the sanitizer.

## Generating a new cartridge

```
python3 agent.py "description of the game to build"
```
Requires the `claude` CLI on `PATH`. `agent.py` calls it in headless print
mode (`claude -p ... --output-format json --max-turns 1`, no tools) with a
system prompt built from `abi.h` and `games/snake.c` as the canonical
example. It extracts the last ```c code block from the reply, lints it
(forbidden includes, no malloc/calloc/realloc/free, must define `get_game`),
then runs the ASan/UBSan validator above. On failure it resumes the *same*
Claude session with the exact compiler/runtime diagnostic and asks for a fix,
up to `MAX_FIX_ATTEMPTS` (4) times. Only a cartridge that passes is written to
`games/<name>/<name>.c` and compiled to `build/<name>.so`.

If `ANTHROPIC_API_KEY` is set in the environment, `agent.py` warns and bills
per-token instead of using the Claude subscription — `unset` it first.

`prompts.txt` holds example prompts (e.g. the full Pong spec) that were fed
to `agent.py` to produce `games/pong.c`.

## Architecture

**`abi.h`** is the contract everything else is built around. It defines:
- `engine_t` — services the host gives a cartridge: `rng`, `milis`, `log`,
  save/load memory, and draw primitives (`draw_clear/rect/text/shape`), all
  as function pointers so cartridges never link against engine/platform code.
- `game_t` — what a cartridge exposes back: `init/update/draw/destroy`,
  declared `width`/`height` (framebuffer is at most 240x240, RGB565), and an
  `ABI_VERSION` for compatibility checks. A cartridge's only external symbol
  is `const game_t *get_game(void)`.

**`engine/core`** (built as static lib `core`, platform-independent, always
built): the fixed-timestep game loop (`loop.c`, `TICK_HZ`=60 with a
spiral-of-death guard capping catch-up steps), input edge-detection
(`input.c`, turns a raw button bitmask into held/pressed/released), the
software framebuffer primitives + built-in font (`draw.c`,
`glcdfont.c`), and the game-select `menu.c`. Every game callback in
`core_run` (`engine/core/loop.c`) receives only ABI types.

**`engine/platform/<target>`** implements `platform.h` (clock, button
polling, framebuffer present, running/home flags) and `loader.h` (how
cartridges are discovered/opened) for one concrete target:
- `linux/`: SDL2 window + keyboard-as-buttons (`main.c`), and a `dlopen`-based
  loader (`loader.c`) that scans `build/*.so` for a `get_game` symbol at
  runtime — cartridges are separate shared objects, loaded/unloaded per play
  session.
- `rp2350/`: ST7789VW-over-SPI + DMA target via the Pico SDK, built for the
  Waveshare Pico-LCD-1.3 (240x240 panel, 5-way joystick + A/B/X/Y buttons, all
  active-low on GPIO). `st7789.c`/`.h` drives the panel (DMA'd framebuffer
  writes); `main.c` polls buttons and drives the same `core_run` loop as
  Linux. There's no `dlopen` on embedded hardware, so every cartridge listed
  in the `GAMES` CMake cache variable (`CMakeLists.txt`, defaults to `snake
  pong space_invaders`) is statically linked into the one firmware image and
  offered in the on-device menu (`engine/core/menu.c`) — since every
  cartridge's sole export is `get_game()` (`abi.h`), each source is compiled
  with `-Dget_game=get_game_<name>` to avoid duplicate-symbol link errors;
  `generated_games.h` (written by `CMakeLists.txt` at configure time) collects
  the renamed symbols into a lookup table that `loader.c` indexes into.

**`games/*.c`**: each file is a self-contained cartridge — no engine headers,
no dynamic allocation, integer-only `update()`, all state in static storage,
`get_game()` as the sole export. `games/snake.c` is the canonical
well-formed example (used verbatim in `agent.py`'s generation prompt).
`games/pong.c` and `games/space_invaders.c` were generated from prompts (see
`prompts.txt` for the Pong spec).

**`tools/runner.c`**: the headless validator described above — the thing
that makes cartridges independently testable without the SDL host.

**`CMakeLists.txt`** (root): `TARGET_PICO` OFF (default) builds
`engine/core` + `engine/platform/linux`; ON builds `engine/core` +
`engine/platform/rp2350` via the Pico SDK instead.
