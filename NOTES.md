# Nemu: working notes (paste this at the start of every session)

Series goal: C++20 emulators for Nintendo consoles, oldest first. Accuracy-first.
Currently: **NES**. Constraints of the AI-assisted workflow: no network in the
sandbox, files don't persist between sessions, no window can be opened there,
no CMake and no SDL there. The core is built and verified headless; anything
needing SDL/CMake/MSVC must be confirmed on the user's machine.

## Status
| Milestone (original plan numbering) | State |
|---|---|
| 1. Scaffolding, ROM loader, core interface | done |
| 2. CPU: all 256 opcodes incl. unofficial; nestest | done: 8991/8991 trace lines identical |
| 3. blargg instr_test-v5, instr_timing, cpu_interrupts_v2 | done: 23/23 (user confirmed on Windows/MSVC) |
| 4+5. PPU: background, scrolling, sprites, sprite-0 hit, VBL/NMI race timing, open bus | done: blargg suite v2 30/30 + pixel tests (user has NOT yet run these on Windows) |
| 6. Controllers + frontend | controllers done+tested; frontend library done+tested; **SDL2 glue written but never compiled against real SDL** (sandbox has none) |
| 7. Mappers 1,2,3,4,7 (then 9/10 ...) | **next** (needed to run most commercial games) |
| 8. APU audio (pulse/triangle/noise/DMC, mixer, resampler) | not started (frame sequencer + length counters exist) |
| 9. Accuracy pass (remaining blargg: apu_test, dmc_dma, mmc3_test, ...) | not started |
| 10. Polish: battery saves, debugger views, config | not started |

M5's exit criterion ("SMB / Donkey Kong playable") cannot be checked without
commercial ROMs; it needs a homebrew/demo ROM run on the user's machine.

## Tests (65 in ctest)
- 11 unit-test programs: archive, cartridge, cpu (interrupts, DMA, NMI), ppu
  (registers, timing, VRAM, open-bus decay), ppu_render (pixel-exact: scrolling,
  attributes, sprites, flips, priority, 8x16, 8-sprite limit, sprite 0), apu,
  controller (shift-register protocol, strobe, open-bus bits, real 6502 code
  reading $4016), and the frontend: frame_pacer, input_map, bmp, app (a scripted
  fake Platform + a real Nes: keypress -> controller -> LDA $4016, pause,
  fast-forward, reset, save/load state, slots, screenshots, drag-and-drop, errors).
- nestest trace comparison (`nestest_runner`), nestest files are in the repo.
- blargg ROMs, NOT redistributed (git-ignored). Put the .nes files, flat, in:
  `nes/tests/roms/blargg/`  (suite v1: instr_test-v5 singles, instr_timing, cpu_interrupts_v2 singles; 23 ROMs)
  `nes/tests/roms/blargg2/` (suite v2: ppu_vbl_nmi 10, vbl_nmi_timing 7, sprite_hit_tests 11, oam_read, ppu_open_bus; 30 ROMs)
  All are mapper 0. Tests are skipped if the folders are missing.
- `blargg_runner`: the $6000 protocol (incl. the $81 delayed-reset case).
- `screen_runner`: the 2005-era ROMs (vbl_nmi_timing, sprite_hit_tests) report on
  screen; it scrapes ASCII tile indices out of nametable 0 (no rendering needed),
  stops at "passed"/"failed". `--ppm out.ppm` dumps the last complete frame.
- Mutation testing is how tests were validated: break the code on purpose, make
  sure a test fails. Repeat this for any new feature. (It found several weak
  tests so far: DMA parity, vertical wrap, fine X, palette-read decay timing.)

## Timing model decisions (all calibrated/verified against blargg ROMs; change with care)
- One CPU cycle = begin (cycles++, APU tick, N PPU dots) -> bus access -> end
  (remaining 3-N dots, NMI edge sampling). **N = 2 for reads, 3 for writes**
  (`Bus::kPpuDotsBeforeRead/Write`). The CPU/PPU phase is not specified anywhere:
  36 combinations of (read dots, write dots, extra NMI hold) were swept against
  25 ROMs; only (2,3,no hold) passed all 25 (next best 24). The $2002/NMI
  suppression window falls out of this; there is no separate NMI hold.
- $2002 read exactly one dot before VBL is set (state scanline 241, dot 1)
  suppresses the flag for that frame. NMI edge is detected by the CPU at the end
  of each cycle.
- $4017 write takes effect after 4 CPU cycles if the cycle count is odd, else 3
  (the opposite fails 4-irq_and_dma).
- Interrupt poll: inputs captured at the start of each cycle. A taken,
  non-page-crossing branch uses the poll from the end of its *first* cycle
  (5-branch_delays_irq). BRK, like hardware interrupts, always lets the first
  handler instruction run. The NMI-hijack vector is chosen after the PC pushes,
  before the status push (2-nmi_and_brk).
- OAM DMA: requested by the $4014 write, performed at the start of the next
  `Cpu::step()` (so the writing instruction's interrupt poll stands): halt cycle,
  +1 alignment cycle if the next cycle index is odd, then 256 read/write pairs.
- PPU position starts at (0,0) at power-on; the 7 reset cycles put it at (0,21),
  matching nestest.log's PPU column (read from the real PPU).
- PPU open-bus latch: per-bit refresh; a bit refreshed with 1 decays ~600 ms
  later (3,221,591 dots). $2002 drives bits 7-5, $2004 all, $2007 palette bits 5-0.

## Renderer (nes/core/ppu.cpp)
- Per-dot background pipeline (16-bit shifters, fetches at the hardware dots,
  coarse-X/fine-Y increments, t->v copies at 257 and 261/280-304), odd-frame skip.
- Sprites: evaluation in ONE step at dot 65 (not cycle-exact, incl. the buggy
  overflow scan), pattern fetch at dots 257-320 through the real pattern-table
  read path (needed for MMC3 A12 counting), 8 output units, lowest slot wins.
- Sprite 0 hit is raised at the dot where the pixel is produced.
- Palette: a fixed FCEUX-style 64-colour table (`kPalette`); emphasis bits are
  ignored; greyscale is implemented. Frontend/palette choice is a TODO.

## Frontend (frontend/)
- `frontend/*.cpp` is SDL-free and fully tested: `App` (main loop, hotkeys, states,
  screenshots, pause, fast-forward x4, pacing), `InputMapper` (keyboard -> port 1,
  gamepad N -> port N+1, opposite directions cancel), `FramePacer` (60.0988 Hz,
  bounded catch-up), `write_bmp`. It talks to the outside only through the
  abstract `Platform` (events, present, clock, sleep, title, fullscreen, errors).
- `frontend/sdl/` (`sdl_platform.cpp`, `main.cpp`) is the ONLY code that touches SDL2:
  a thin translation layer, ~430 lines incl. main.cpp, opt-in via `-DNEMU_BUILD_FRONTEND=ON`.
  UNVERIFIED against real SDL: the sandbox has none. `make sdl-syntax-check`
  type-checks it against `tools/mock_sdl/SDL.h`, a hand-written stand-in made from
  the same memory as the glue: it catches typos, not API misuse.
- Things to eyeball on first real run: window opens at 3x, picture is crisp and not
  blurred, keyboard + gamepad work, no tearing/stutter, title shows ~60.1 fps,
  drag-and-drop loads, F5/F8 round trip, F12 writes a .bmp beside the ROM, closing
  the window exits cleanly. No audio yet (M8).

## Architecture
- `common/`: types, `Archive` (one `serialize()` per component, saves and loads),
  `Console` interface (load/reset/run_frame/video/audio/input/save_state).
- `nes/core/`: `Cpu` (per-cycle bus accesses; each access = begin/end cycle),
  `Bus` (decode + clock + NMI/IRQ lines + DMA request), `Ppu`, `Apu`,
  `Cartridge`/`Mapper` (NROM only so far), `Nes` (Console impl), `trace`.
- Components raise interrupts via the Bus; the CPU pulls them. Nothing holds a
  CPU pointer. The Ppu owns its framebuffer (heap, 256x240 0x00RRGGBB; not saved
  in states). Save state format version 2 (rom hash checked).

## Known gaps / TODOs
- Frontend: no audio (M8), no rewind, no config file, no debugger views, no 8:7 pixel
  aspect option, no battery (SRAM) saves (needs mappers, M7/M10). SDL glue unverified.
- APU: only frame sequencer, length counters, $4015. No waveforms/envelopes/
  sweep/linear counter/DMC (nor DMC DMA stalls / DMC IRQ) -> M8.
- PPU: sprite evaluation not cycle-exact; $2004/$2007 behaviour *during rendering*
  (OAM access, v glitches) not modeled; PPUMASK write latency not modeled; the
  ~29658-cycle register warm-up after reset not modeled; no emphasis; NTSC only.
- Unstable unofficial opcodes (XAA $8B, LXA $AB, SHA/SHX/SHY/TAS) use the
  common emulated behaviour; blargg excludes most of them.
- Save states are host-endian. Power-on RAM is zeroed (real HW is unspecified).
- Only mapper 0 exists; any other mapper is a clean "not supported" error.

## Environment (user's machine)
Windows, MSVC/Visual Studio generator (multi-config), project path contains
spaces (OneDrive). Consequences: use CMake, not the Makefile (POSIX-only);
ctest needs `-C <config>` (without it ctest prints "Test Passed" with
`Command: NOT_AVAILABLE`: nothing ran); avoid shell-isms in build files; the SDL2
frontend must be set up for Windows (vcpkg or SDL2 dev package via CMake).

## Gotcha: stale builds after extracting a new zip over an old tree
Zip entries carry naive local times (the sandbox is UTC; the user is UTC+1/+2), so
extracted files can look *older* than the user's existing object files. The build
then skips recompiling them and links objects compiled against the old struct
layout (Nes/Bus/Ppu change often): wrong register reads, then SEGFAULT in every
test that constructs a `Nes` and whose own .cpp did not change (seen after the
renderer drop: 55/60 SEGFAULT). Fix: delete `build/` (or `cmake --build build
--clean-first`) after every extract. Zips are now stamped a few hours ahead.
Diagnostic: run `nestest_runner` directly; a stale build usually crashes at once.

## Build / test
    # Windows / any generator (primary). To also build the emulator app:
    #   cmake -B build -DNEMU_BUILD_FRONTEND=ON   (downloads+builds SDL2 unless it is installed)
    #   cmake --build build --config Release --target nemu ;  build\Release\nemu.exe game.nes
    # Windows / any generator, tests only:
    cmake -B build
    cmake --build build --config Debug
    ctest --test-dir build -C Debug --output-on-failure
    cmake -B build -DEMU_SANITIZE=ON        # GCC/Clang only
    # POSIX sandbox (what I can verify): make test
