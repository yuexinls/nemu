# Nemu: working notes (paste this at the start of every session)

Series goal: C++20 emulators for Nintendo consoles, oldest first. Accuracy-first.
Currently: **NES**. Constraints of the AI-assisted workflow: no network in the
sandbox, files don't persist between sessions, no SDL window can be opened
there, so the core is built and verified headless.

## Status
| Milestone | State |
|---|---|
| 1. Scaffolding, ROM loader, core interface | done |
| 2. CPU (all 256 opcodes incl. unofficial), nestest | done: 8991/8991 trace lines identical |
| 3. blargg instr_test-v5 (16), instr_timing (2), cpu_interrupts_v2 (5) | **done: 23/23 pass** |
| 4. PPU rendering (bg, sprites, scrolling, sprite 0 hit) | **next** (timing + registers + VRAM already exist) |
| 5-10. frontend, mappers, APU audio, accuracy pass, polish | not started |

Test inventory: nestest trace, 5 unit-test executables (cartridge, cpu, ppu, apu,
archive), 23 blargg ROMs. `make test` / ctest runs all of it in about a second.

## Timing model decisions (all verified against blargg ROMs; change with care)
- One CPU cycle = begin (cycles++, APU tick, **2 PPU dots**) -> bus access ->
  end (**1 PPU dot**, NMI edge sampling). `NEMU_PPU_DOTS_BEFORE=2` is the only
  value of {0,1,2,3} that passes both 2-nmi_and_brk and 3-nmi_and_irq. The
  CPU/PPU phase is not specified anywhere; this is empirical calibration.
- $4017 write takes effect after 4 CPU cycles if the write cycle count is odd,
  else 3 (`NEMU_APU_ODD_IS_4=1`; 0 fails 4-irq_and_dma).
- Interrupt poll: inputs captured at the start of each cycle. A taken,
  non-page-crossing branch uses the poll from the end of its *first* cycle
  (5-branch_delays_irq). BRK, like hardware interrupts, always lets the first
  handler instruction run. The NMI-hijack vector decision happens after the PC
  pushes, before the status push (2-nmi_and_brk).
- OAM DMA: requested by the $4014 write, performed at the start of the next
  `Cpu::step()` (so the writing instruction's interrupt poll stands): halt
  cycle, +1 alignment cycle if the next cycle index is odd, 256 read/write pairs.
- PPU position starts at (0,0) at power-on; the 7 reset cycles put it at (0,21),
  matching nestest.log's PPU column (now read from the real PPU).

## blargg ROMs
All are mapper 0 (NROM-256), so MMC1 is NOT needed for them. Not redistributed
in the repo: put the .nes files in `nes/tests/roms/blargg/` (git-ignored).
`blargg_runner` implements the $6000 protocol incl. the $81 delayed-reset case.

## Architecture
- `common/`: types, `Archive` (one `serialize()` per component, saves and loads),
  `Console` interface (load/reset/run_frame/video/audio/input/save_state).
- `nes/core/`: `Cpu` (per-cycle bus accesses; every access calls `Bus::tick()`),
  `Bus` (decode + clock + NMI/IRQ lines), `Cartridge`/`Mapper`, `Nes` (Console impl),
  `trace` (Nintendulator-format log lines).
- Interrupt polling: inputs are captured at the *start* of every cycle, so after
  the last cycle they equal the state at the end of the penultimate cycle.
- Components raise interrupts via `Bus::set_nmi_line` / `set_irq_line`; the CPU
  pulls them. No component holds a CPU pointer.

## Known gaps / TODOs (each has a home in a later milestone)
- PPU/APU/controllers are stubs on the bus ($2000-$401F reads = open bus).
  `Nes::run_frame` is a placeholder that runs 29781 CPU cycles.
- Trace PPU column is derived (3 x CPU cycles); replace with real PPU position (M4).
- Taken-branch interrupt-poll skip is implemented but only verifiable with
  blargg `5-branch_delays_irq` (needs APU IRQ). Same for NMI/BRK hijack timing details.
- OAM DMA / DMC DMA CPU stalls not modeled yet (Bus will need a stall hook).
- Unstable unofficial opcodes (XAA $8B, LXA $AB, SHA/SHX/SHY/TAS) use the
  common emulated behavior; blargg excludes most of them.
- Save states are host-endian. Power-on RAM is zeroed (real HW is unspecified).
- `CMakeLists.txt` could not be run in the sandbox (no CMake); first user run
  on Windows built all targets, test results pending. `Makefile` is POSIX-only
  and is what the sandbox verifies with.

## Verification done in M1-2
- nestest log: byte-identical (CRLF aside). Mutation-tested: 4 deliberate CPU
  bugs each caught at a different log line.
- Unit tests: cartridge parsing (iNES/NES 2.0/error paths), archive, CPU
  interrupts (NMI edge, IRQ level + CLI delay, BRK, hijack, KIL), save-state
  round trip / rejection. 4 interrupt mutations each caught.
- Entire suite clean under ASan + UBSan.

## Environment (user's machine)
Windows, MSVC/Visual Studio generator (multi-config), project path contains
spaces (OneDrive). Consequences: use CMake, not the Makefile (POSIX-only);
ctest needs `-C <config>`; avoid shell-isms in build files; the SDL2 frontend
(M6) must be set up for Windows (vcpkg or SDL2 dev package via CMake).
Beware: ctest prints "Test Passed" with `Command: NOT_AVAILABLE` when -C is missing.

## Build / test
    # Windows / any generator (primary):
    cmake -B build
    cmake --build build --config Debug
    ctest --test-dir build -C Debug --output-on-failure
    make test                      # POSIX only (sandbox-verified)
    # PPU/APU phase experiments: make BUILD=build-x CXXFLAGS='-std=c++20 -O2 -DNEMU_PPU_DOTS_BEFORE=1' ...
    cmake -B build -DEMU_SANITIZE=ON
