# Nemu: working notes (paste this at the start of every session)

Series goal: C++20 emulators for Nintendo consoles, oldest first. Accuracy-first.
Currently: **NES**. Constraints of the AI-assisted workflow: no network in the
sandbox (except package registries), files don't persist between sessions, no
window can be opened there, no SDL there. CMake is NOT preinstalled but
`pip install --break-system-packages cmake` works (since M7 the CMake build and
ctest are verified in the sandbox with GCC). The core is built and verified
headless; anything needing SDL/MSVC must be confirmed on the user's machine.

## Status
| Milestone (original plan numbering) | State |
|---|---|
| 1. Scaffolding, ROM loader, core interface | done |
| 2. CPU: all 256 opcodes incl. unofficial; nestest | done: 8991/8991 trace lines identical |
| 3. blargg instr_test-v5, instr_timing, cpu_interrupts_v2 | done: 23/23 (user confirmed on Windows/MSVC) |
| 4+5. PPU: background, scrolling, sprites, sprite-0 hit, VBL/NMI race timing, open bus | done: blargg suite v2 30/30 + pixel tests |
| 6. Controllers + frontend | done. User-verified on Windows with real games (Super Mario Bros., Ice Climber): video, keyboard, gamepad, F5/F8 + slots, F11, F12 (.bmp), pacing all fine. SDL glue + CMake frontend option now confirmed working |
| 7. Mappers + battery saves | done in the sandbox (GCC + CMake 4.x), **not yet run on Windows/MSVC**: mappers 0, 1, 2, 3, 4, 7, 9, 10, 11, 28, 34, 66, 69, 78, 118, 180; blargg mmc3_test 7/7; Holy Mapperel 40/40; `.sav` files |
| 8. APU audio (pulse/triangle/noise/DMC, mixer, resampler) | done in the sandbox, **SDL audio output not yet heard on Windows** |
| 9. Accuracy pass (remaining blargg: apu_test, dmc_dma, ...) | not started (mmc3_test done in M7) |
| 10. Polish: debugger views, config, PNG screenshots | not started (battery saves done in M7) |

M5's exit criterion ("SMB / Donkey Kong playable") cannot be checked without
commercial ROMs; it needs a homebrew/demo ROM run on the user's machine.

## Tests (114 in ctest with all ROM folders present; 14 without any test ROMs)
- 13 unit-test programs: archive, resampler (sample counts, DC gain, pass band,
  >60 dB rejection of tones that would alias), cartridge (incl. battery RAM via the Console
  interface), mapper (every mapper's banking, mirroring, RAM enable/protect, IRQ
  counters, CHR latches, bus conflicts; plus a save-state round trip of every
  mapper, saved mid-count / with an IRQ pending), cpu (interrupts, DMA, NMI), ppu
  (registers, timing, VRAM, open-bus decay, sprite-fetch dots on the PPU address
  bus), ppu_render (pixel-exact: scrolling,
  attributes, sprites, flips, priority, 8x16, 8-sprite limit, sprite 0), apu
  (frame sequencer, length counters; pulse pitch/duty/phase/sweep incl. muting
  and the reload flag; envelopes; triangle linear counter; noise LFSR lengths in
  both modes; DMC output unit, reader, IRQ, looping, address wrap; the DMC stall
  through a real CPU on both cycle parities; mixer formulas; output path: pitch
  of a 440 Hz square, DC removal, 48 kHz rate, rate scale; save-state round trip),
  controller (shift-register protocol, strobe, open-bus bits, real 6502 code
  reading $4016), and the frontend: frame_pacer, input_map, bmp, app (a scripted
  fake Platform + a real Nes: keypress -> controller -> LDA $4016, pause,
  fast-forward, reset, save/load state, slots, screenshots, drag-and-drop, errors,
  battery saves: read at load, written after a second of play / on quit / on ROM
  switch / on destruction, wrong-size file ignored; sound: priming, rate control
  both ways, dropping a stale queue, silence while paused / fast-forwarding /
  muted, M key, --mute, no audio device).
- nestest trace comparison (`nestest_runner`), nestest files are in the repo.
- blargg ROMs, NOT redistributed (git-ignored). Put the .nes files, flat, in:
  `nes/tests/roms/blargg/`  (suite v1: instr_test-v5 singles, instr_timing, cpu_interrupts_v2 singles; 23 ROMs)
  `nes/tests/roms/blargg2/` (suite v2: ppu_vbl_nmi 10, vbl_nmi_timing 7, sprite_hit_tests 11, oam_read, ppu_open_bus; 30 ROMs)
  `nes/tests/roms/blargg3/` (mmc3_test: 1-clocking .. 6-MMC6; 7 ROMs, mapper 4)
  `nes/tests/roms/holymapperel/` (Damian Yerrick's Holy Mapperel `testroms/`: 40 ROMs, M*.nes)
  Tests are skipped if the folders are missing.
- MMC3 revisions: 1-5 and 5-MMC3 test the newer (rev B) IRQ behaviour, the default.
  6-MMC3_alt and 6-MMC6 need the original behaviour: `blargg_runner --mmc3-alt`
  (sets `MapperOptions::mmc3_old_irq`). Each revision fails the other's ROMs; expected.
- `holymapperel_runner`: the ROMs print a report on screen (same nametable scraper
  as screen_runner, `nes/tests/screen_text.h`; tiles 1-26 = A-Z). Expectations come
  from the FILE NAME, which encodes the board:
  `M<mapper>[.<submapper>]_P<prg>K[_C<chr rom>K|_CR<chr ram>K][_S<save>K|_W<work ram>K][_V|_H...]`.
  Checks: mapper number line, "<prg>K PRG ROM", "PRG RAM OK" (or "MISSING" when the
  name has no _S/_W), "CHR ROM OK"/"CHR RAM OK", "DETAILED TEST RESULT: 0000".
  CMake names the tests with NAME_WLE (not NAME_WE: `M78.3_...` contains a dot).
- `blargg_runner`: the $6000 protocol (incl. the $81 delayed-reset case).
- `screen_runner`: the 2005-era ROMs (vbl_nmi_timing, sprite_hit_tests) report on
  screen; it scrapes ASCII tile indices out of nametable 0 (no rendering needed),
  stops at "passed"/"failed". `--ppm out.ppm` dumps the last complete frame.
- Mutation testing is how tests were validated: break the code on purpose, make
  sure a test fails. Repeat this for any new feature. (It found several weak
  tests so far: DMA parity, vertical wrap, fine X, palette-read decay timing.)
  M8: 72 audio mutants (APU units, DMC, mixer, filters, resampler, CPU stall,
  App audio logic) against the unit tests: all killed except 2 equivalent ones
  (noise output from LFSR bit 1 = the same sequence one step later; the FIR
  normalization changes DC gain by 0.009%). It found: untested sequencer
  direction/phase, sweep reload flag and shift 0, envelope divider reload, the
  5-step immediate quarter clock, triangle control reload, the noise long-mode
  length and envelope, the DMC 126 ceiling, and two broken tests (a save-state
  test that silenced the channels it meant to compare; a stall test that
  accepted 3 or 4 instead of pinning both parities).
  M7: 72 mapper/PPU mutants + 9 battery-save mutants against the unit tests alone
  (no ROMs): all killed except one equivalent mutant (MMC3 `irq_reload_` in the
  rev B path; commented in mmc3.cpp). It found: untested high bank bits on
  AxROM/Color Dreams/GxROM, MMC1 reset(), MMC2 exact-row latch, FME-7 counter
  bytes/enable/RAM write-protect/$6000 ROM bits, a save-state check that missed
  CHR RAM and IRQ state, no unit test of sprite-fetch dots, and dead code.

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
  overflow scan), 8 output units, lowest slot wins. Fetches in dots 257-320 are
  at their hardware dots, through the real pattern-table read path: each 8-dot
  slot = garbage NT fetches at +0 and +2, pattern low at +4, high at +6
  (`fetch_sprite_low/high`, state `sprite_addr_`/`sprite_lo_` is saved). So the
  first A12 rise of a line (sprites at $1000) is at dot 261. Empty slots fetch
  tile $FF. This exact timing is what makes mmc3_test 4-scanline_timing pass.
- Every address the PPU puts on its bus below $3F00 is reported to mappers that
  ask for it (`Mapper::ppu_address`), including the $2006/$2007 address after its
  post-increment (needed by mmc3_test 3-A12_clocking).
- Sprite 0 hit is raised at the dot where the pixel is produced.
- Palette: `nes/core/palette.h`, 512 entries (64 colours x 8 emphasis states),
  GENERATED by `tools/gen_palette.py` from the 2C02's measured composite-signal
  voltages (nesdev wiki "NTSC video"), decoded as YIQ by an ideal TV: phase offset
  3.9/12 cycle, chroma gain 1.5 (agrees with the Nestopia-YUV/Mesen-default palette
  within a few RGB steps), no gamma correction. Greys: $00 = 0x666666,
  $10 = 0xAEAEAE, $20 = white. The pre-M7.1 table (0x545454 / 0x989698 / 0xECEEEC
  greys) made every game look too dark: the user noticed it against another
  emulator. Emphasis (PPUMASK bits 5-7) and greyscale are implemented. A palette
  choice in the frontend is still a TODO.

## Frontend (frontend/)
- `frontend/*.cpp` is SDL-free and fully tested: `App` (main loop, hotkeys, states,
  screenshots, pause, fast-forward x4, pacing), `InputMapper` (keyboard -> port 1,
  gamepad N -> port N+1, opposite directions cancel), `FramePacer` (60.0988 Hz,
  bounded catch-up), `write_bmp`. It talks to the outside only through the
  abstract `Platform` (events, present, clock, sleep, title, fullscreen, errors).
- `frontend/sdl/` (`sdl_platform.cpp`, `main.cpp`) is the ONLY code that touches SDL2:
  a thin translation layer, ~430 lines incl. main.cpp, opt-in via `-DNEMU_BUILD_FRONTEND=ON`.
  Verified against real SDL2 on the user's Windows machine (M6). The sandbox has
  no SDL: `make sdl-syntax-check` type-checks it against `tools/mock_sdl/SDL.h`,
  a hand-written stand-in: it catches typos, not API misuse.
- (All of the following were eyeballed and confirmed by the user.) Things checked on first real run: window opens at 3x, picture is crisp and not
  blurred, keyboard + gamepad work, no tearing/stutter, title shows ~60.1 fps,
  drag-and-drop loads, F5/F8 round trip, F12 writes a .bmp beside the ROM, closing
  the window exits cleanly.

## Audio (M8)
- `Apu` (nes/core/apu.*): pulse x2 (duty sequencer counts down from 0 after a
  $4003 write; envelope; sweep, whose target mutes the channel even while the
  sweep is disabled; pulse 1 negates with ones' complement), triangle (timer at
  CPU rate, linear counter; holds its level when stopped: no click), noise
  (15-bit LFSR, tap 1 or 6), DMC (output unit, memory reader, IRQ, loop, $4011).
  Pulse/noise timers run at half the CPU rate. Frame sequencer: quarter frames
  clock envelopes + linear counter, half frames lengths + sweeps; a 5-step $4017
  write clocks both at once.
- DMC fetch = CPU-side DMA (`Cpu::run_dmc_dma`), taken before the next READ cycle
  (writes cannot be halted): halt + dummy (both repeat the halted read, side
  effects included) + alignment if needed + fetch = 3 or 4 cycles. Simplified on
  purpose: interplay with OAM DMA (should cost 2 there), load vs reload timing,
  and other dmc_dma ROM details are M9.
- Mixer: the nonlinear formulas as tables (pulse 95.52/(8128/n+100), tnd
  163.67/(24329/n+100), n = 3T + 2N + D). Then the console's analog stages at CPU
  rate: high-pass 90 Hz, high-pass 440 Hz, low-pass 14 kHz (first-order each).
  The triangle idles at level 15, so power_on starts the filters settled on that
  DC level (otherwise every ROM load pops).
- `common/resampler.h` (console-agnostic): box-average into 4 x 48 kHz with
  fractional bin edges, then a 64-tap Blackman-windowed sinc (cutoff 0.45 x
  48 kHz) keeping 1 sample in 4. Measured: 15 kHz passes at -0.1 dB, 37 kHz
  aliases arrive ~80 dB down. Output s16 stereo (mono duplicated), FIFO capped
  at 65536 frames. Not in save states (not machine state).
- Console API: `audio_sample_rate()` (48000), `drain_audio()`,
  `set_audio_rate_scale()`. Platform API: `open_audio/queue_audio/audio_queued/
  clear_audio` (defaults: no sound). SDL: `SDL_QueueAudio`, 512-sample device
  buffer, SDL converts if the device wants another format.
- App: queues each frame's samples; target queue 50 ms; rate scale = 1 + 0.5% x
  (target - queued) / target, clamped; primes 25 ms of silence when the queue
  is empty; drops a queue > 4 x target; silent while paused / fast-forwarding /
  muted (M, --mute). Video pacing stays the master clock.
- Cost: about 11% of emulation time unoptimized, ~14x real time overall at -O2.
- Listening check done in the sandbox: a tune rendered through the real path
  had every spectral peak at the expected note frequency.

## Architecture
- `common/`: types, `Archive` (one `serialize()` per component, saves and loads),
  `Console` interface (load/reset/run_frame/video/audio/input/save_state).
- `nes/core/`: `Cpu` (per-cycle bus accesses; each access = begin/end cycle),
  `Bus` (decode + clock + NMI/IRQ lines + DMA request), `Ppu`, `Apu`,
  `Cartridge`/`Mapper`, `Nes` (Console impl), `trace`.
- Mappers (`nes/core/mappers/`): `Mapper` base has banking helpers that wrap
  modulo the memory size; optional services are opt-in flags: `wants_cpu_cycles`
  (FME-7 counter), `wants_ppu_address` (MMC3 A12). Revision switches live in
  `MapperOptions` (`Nes::options()`, take effect at the next load). Files: nrom,
  simple_mappers (2, 3, 7, 11, 28, 34, 66, 78, 180), mmc1, mmc2 (9, 10), mmc3
  (4, 118), fme7 (69; the 5B sound is not emulated).
  Mapper details learned the hard way: MMC1 ignores the second write of a
  read-modify-write (consecutive cycles); mapper 34 is BNROM with CHR RAM and
  NINA-001 with CHR ROM (or submapper); mapper 78 defaults to submapper 3 (Holy
  Diver, H/V mirroring); mapper 28 (Action 53): in the single-screen modes the
  page is mode-register bit 0, and bit 4 of a write to register $00/$01 updates
  that bit (found by experiment against Holy Mapperel); power-on state must make
  the reset vector reachable.
- Battery saves: `Console::save_ram()/load_save_ram()` (default: none). `Nes`
  exposes the PRG RAM block when the header's battery bit is set. `App` keeps
  `<rom stem>.sav` (in `data_dir` if set, else beside the ROM), written via a
  .tmp file + rename. A shorter file fills the start; a larger one is ignored.
- Components raise interrupts via the Bus; the CPU pulls them. Nothing holds a
  CPU pointer. The Ppu owns its framebuffer (heap, 256x240 0x00RRGGBB; not saved
  in states). Save state format version 4 (rom hash checked; 4 = APU channels).

## Known gaps / TODOs
- Frontend TODO: screenshots as PNG (not JPG: lossy artifacts ruin pixel art; needs a small
  PNG/deflate writer, no zlib dependency), no rewind, no config file, no debugger views, no 8:7 pixel
  aspect option.
- APU (for M9): DMC DMA timing details (see Audio), $4015/length-counter corner
  cases that blargg's apu_test checks (writes landing on a clock, etc.), no
  expansion audio (VRC6, Sunsoft 5B, MMC5, N163), NTSC tables only. No audio
  while fast-forwarding (by design), no volume control beyond mute.
- License: MPL 2.0. Every .cpp/.h starts with the 5-line `// Copyright (c) 2026
  Nemu ...` notice (CMakeLists.txt, Makefile, .py: same text with `#`). New files
  must get it too; gen_palette.py emits it into palette.h.
- PPU: sprite evaluation not cycle-exact; $2004/$2007 behaviour *during rendering*
  (OAM access, v glitches) not modeled; PPUMASK write latency not modeled; the
  ~29658-cycle register warm-up after reset not modeled; NTSC only (no PAL/Dendy).
- Unstable unofficial opcodes (XAA $8B, LXA $AB, SHA/SHX/SHY/TAS) use the
  common emulated behaviour; blargg excludes most of them.
- Save states are host-endian. Power-on RAM is zeroed (real HW is unspecified).
- Mappers outside the list above are a clean "mapper N is not supported yet" error.
  No MMC5, VRC*, Namco 163, expansion audio. MMC3 IRQ revision is a global option,
  not chosen per game (NES 2.0 submapper is not consulted for it).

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
    # POSIX sandbox: make test   (or pip-install cmake and use the commands above)
    # Mutation testing: a throwaway script applied exact-text mutations, rebuilt,
    # and ran the unit tests (not kept in the repo; the mutation list is described
    # under Tests).
