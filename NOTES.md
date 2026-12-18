# Nukora: working notes (paste this at the start of every session)

Series goal: C++20 emulators for Nintendo consoles, oldest first. Accuracy-first.
Currently: **NES**. Constraints of the AI-assisted workflow: no network in the
sandbox (except package registries), files don't persist between sessions, no
real window can be opened there. CMake is NOT preinstalled but
`pip install --break-system-packages cmake` works; apt works too (M11:
`apt-get install qt6-base-dev qt6-declarative-dev libsdl2-dev libgl-dev libqt6sql6-sqlite` plus
the qml6-module-qtquick-{controls,templates,layouts,window,dialogs},
qml6-module-qtqml-workerscript and qml6-module-qt-labs-platform packages).
Everything is built and tested headless there (GCC); anything visible or
audible, and MSVC, must be confirmed on the user's machine.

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
| 9. Accuracy pass (the user's remaining blargg/nes-test-roms suites) | done in the sandbox: 45 more ROM tests, all passing; **not yet run on Windows** |
| 10. Multi-console foundation (re-planned with the user after M9) | done in the sandbox: Console interface v2, core registry, NES ported, test console, role-based input, save-state file header, IPS/BPS, emulation thread (opt-in); **not yet run on Windows** |
| 11. Qt 6 Quick shell, playable | done in the sandbox (Qt 6.4, offscreen + software renderer): App split into Session + SDL loop, window-free SDL audio/gamepads, `nukora-qt` (menus, scene-graph picture, drag and drop, toasts); **not yet run on Windows with Qt 6.12** |
| 11 (follow-up) | user-verified on Windows (Qt 6.12, 180 Hz screen): smooth with display sync |
| 12. Library manager | done in the sandbox: central data folder (%APPDATA%\Nukora) with import of old saves, game library (SQLite via Qt SQL, games by SHA-1 without dump header, background scan), list page with snapshots, play time, last played, search, sort, favorites, hidden games, settings remembered; **not yet run on Windows** |
| 13. Polish | done: PNG screenshots, settings window (remapping, volume, video), box art + names from libretro, cheats (Game Genie, RAM codes) + mods (IPS/BPS per game), RetroAchievements softcore (rcheevos v12.5.0). User-verified on Windows, with the follow-ups (icon, unlock card, screenshots page, library badges, credits, build speed, display sync, achievement lists kept) |
| Release v0.4.0-alpha | everything to the end of M13 and its follow-ups: docs/release-notes/v0.4.0-alpha.md |
| Release v0.5.0-alpha (prepared) | the SNES and its chips (M14-M27), the rename, the speedrun groundwork, the distribution build (version in common/version.h, install/CPack zip, portable mode, release workflow): docs/release-notes/v0.5.0-alpha.md |
| SNES core | planned with the user (M14-M20+): see "SNES plan" below |
| 14. 65C816 CPU (snes/core/w65816.*) | done; user-verified on Windows (SingleStepTests in ctest) |
| 15. 5A22 system (snes/core/cpu, ppu, cartridge, snes) | done; user-verified on Windows (all tests pass) |
| 16. SPC700 + S-SMP (snes/core/spc700, apu) | done; user moved on to M17 (and blargg's spc_smp / spc_timer / spc_mem_access_times pass on it) |
| 17. S-DSP (snes/core/dsp) | done: blargg spc_dsp6 (incl. every V1-V9 / misc timing test), snes_dsp_test, .spc player (snes_spc_play); the user listened to the WAVs ("besides popping, good": the pops were analysed, see M17) |
| After M17 (the user's Zelda report) | network requests on their own thread (achievement freezes), NES "no sprite limit" option (off by default), snes_spc_play fade-out |
| After M18 (the user's A Link to the Past report) | Windows ctest 240/256 → the 16 failures were snes_frame_check reading CRCs into a 32-bit `long` (fixed); battery saves written on their own thread; nukora.log (rcheevos at INFO, each achievement's state at load, slow emulation steps, interface stalls); unsupported achievements marked in the list; SNES Game Genie |
| After M19 (the user: "one or two freezes walking around Kakariko") | interface-thread stalls removed: the library's play-time write every 30 s no longer resets the game list (rows update in place), SQLite in WAL mode with synchronous=NORMAL, the library snapshot PNG saved on a pool thread |
| 27. ST010/ST011 (snes/core/upd7725: the uPD96050) | done in the sandbox with the user's st010.rom/st011.rom (52 KiB each; sha1 6472828403de... / fecbae2cec76..., in snes/tests/firmware here, never zipped): ST010's multiply command runs on the real firmware, ST011 reaches its command loop; snes_st01x_test. Not yet run on F1 ROC II or Morita Shougi. ST018 (ARM, one game): left out until someone asks |
| 26. CX4 (snes/core/cx4) | the user: Mega Man X2 and X3 "work really nicely", no graphical bugs or wrong 3D. Here: runs Mega Man X2 (the user's ROM, in snes/tests/roms/games here, never zipped): its boot self-test, the intro, the title's 3D wireframe X, the intro stage and its boss; snes_game_mega_man_x2 (when the ROM and cx4.rom are there) and snes_cx4_test. The first version (written from memory) failed the game's "IMMEDIATE REGISTER" test: HALT and the compare opcodes were misplaced; then checked line by line against bsnes' HG51B and hitachidsp sources (read as documentation) |
| 25. OBC-1 (snes/core/obc1) | the user: Metal Combat "ran well" (a stagger in one transition: maybe the game). Done: its 8 KiB RAM at $6000, sprite ports, packed high bits; snes_obc1_test |
| 24. SPC7110 (snes/core/spc7110) | runs Tengai Makyou Zero (the user's ROM, in snes/tests/roms/games, never zipped): the cartridge's own SPC7110 CHECK PROGRAM passes every line (registers, RAM buses, data port, MUL, DIV, decompression length, data port with offset and step, RTC TIME), then the backup set-up, the intro and title art (decompressed) and the clock-setting screen; snes_game_tengai_makyou_zero (when the ROM is there) and snes_spc7110_test. Cross-checked (sandbox only, with the user's OK; not part of Nukora) against snes9x's spc7110dec, the 2008 decoder by byuu and neviksti: 3000 random streams in all three modes, 6.06 M bytes, identical (a deliberately offset run differs at once) |
| 23. S-DD1 (snes/core/sdd1) | done in the sandbox: bank windows, DMA watching, the decompressor (Andreas Naive's algorithm); snes_sdd1_test. the user: Star Ocean "works really well"; the cross-check against snes9x's decompressor: 4000 streams, every header, 4.2 M bytes, no difference |
| Windows ctest after M22 | all 286 pass (fewer than here: undisbeliever's ROMs, built here and never zipped, and snes_dsp1_test, which wants dsp1b.rom in snes/tests/firmware/) |
| 22. SA-1 (snes/core/sa1) | the user: "works like a charm". Earlier: done in the sandbox: the SA-1 CPU (the same W65816 core) at 10.74 MHz, I-RAM, BW-RAM (windows and the 2/4-bpp bitmap), Super MMC, arithmetic, variable-length bits, timer, DMA, character conversion types 1 and 2, interrupts both ways, save states; snes_sa1_test. No SA-1 test ROMs or games here: **not yet run on a real SA-1 game** |
| After M21 (DSP works; "no box art for Star Fox (USA) (Rev 2)") | libretro-thumbnails keeps some revisions as git symbolic links, which raw GitHub serves as the 20-byte name of the target: Metadata now follows such a link (up to 3) |
| 21. DSP-1 to DSP-4 (snes/core/upd7725) | the user: "works as expected". Earlier: done in the sandbox with the user's dsp1b.rom: the DSP-1's own firmware multiplies (5 cases incl. negatives), gives sin/cos of 0/45/90/180 degrees and the radius exactly, on all three board maps, across a save state; firmware looked up in <data>/firmware; **not yet run on Windows** |
| After M20 (Star Fox played fine; no box art) | box art also by title when the database does not know the file's contents (GoodTools names, other dumps), preferring the file's region; library schema 5 asks again for games that had none |
| 20. Super FX (snes/core/gsu) | the user played Star Fox: no issues (its slowdown is the game's). Earlier: | done in the sandbox: all 31 of PeterLemon's GSU instruction tests pass, his 27 GSU graphics demos match his screenshots (one screenshot off by 2 lines, see M20), snes_gsu_test; **not yet run on Windows** (no Super FX game here) |
| 19. SNES compatibility | done in the sandbox: the user's A Link to the Past and Super Mario World play without issue; SNES Game Genie; CGRAM/OAM accesses while the PPU draws go where it reads; no sprites on the line(s) after the display is switched on mid-frame; diagnostics (nukora.log) and battery saves on their own thread; **not yet run on Windows** |
| 18. SNES picture + frontend (snes/core/ppu_render, snes_console) | the user played A Link to the Past to the first heart container: fine apart from a one-second freeze (first enemy hit) and the Lamp achievement not unlocking (not a bug: per its comments it needs Zelda's cell chest opened and no chest before it; the freeze is under watch with nukora.log). Done in the sandbox: all BG modes 0-7 (incl. Mode 7, EXTBG, hires 5/6, pseudo-hires, interlace, mosaic, offset-per-tile), sprites with both limits, windows, colour math, brightness, mid-line catch-up; Console adapter (48 kHz audio, 12 buttons, .srm, states, PAR cheats, region option, RA console 3); PeterLemon's PPU demos pixel-identical to his screenshots; **not yet run on Windows** |
| Later polish: debugger views, config file, PNG screenshots | not started |

The user's target architecture (Whiteboard "Nukora architecture and roadmap"):
Qt 6 Quick/QML shell -> library manager + integrations -> emulation host
(own thread) -> common emulator interface -> cores (NES, test console, SNES,
N64). Decisions agreed in the M9->M10 discussion: cores stay headless (no SDL in
a core); the game is drawn inside Qt Quick (scene-graph texture), SDL kept only
for gamepads and audio; no separate SDL window next to Qt; games identified by
hash; metadata owned by the library; IPS/BPS applied at load.

M5's exit criterion ("SMB / Donkey Kong playable") cannot be checked without
commercial ROMs; it needs a homebrew/demo ROM run on the user's machine.

## Tests (256 in ctest here with every ROM folder, both SingleStepTests suites and the Qt shell)
- M18 added: `snes_ppu_test` (hand-made scenes, pixel by pixel: tiles,
  palettes, flips, the one-line offset, 16x16 tiles and 64-wide maps, BG3
  priority, sprites (sizes, flips, X wrap, OAM order over priority, OAMADD
  rotation), range/time over in vblank, windows (AND/XOR/invert), colour
  math (add/sub/half/sub screen/clip/prevent), brightness, forced blank,
  mosaic, offset-per-tile, Mode 7 (identity, outside, flip), hires + interlace,
  a mid-line write by a real H/V IRQ, save states; prints a speed);
  `snes_console_test` (the stereo resampler's pitch/level/rate scale, load and
  refuse, coprocessor carts refused by chip name, 48000 samples/s, inputs,
  .srm, states incl. another game's and a cut one, read patches through the
  FastROM mirror, region option, the registry); `snes_ppu_<demo>` x18
  (snes_frame_check: PeterLemon's PPU demos and his Monster Farm Jump title
  after N frames against a CRC; the pictures were first compared with his own
  screenshots: 0 differing pixels, except two whose references are resized or
  use another colour conversion); cheats_test's SNES block; qt_shell_test's
  SNES block (a .sfc opens in the SNES core, 256x224 at 8:7); network_test
  (requests off the caller's thread, answers on it, none after it is gone);
  ppu_render_test's no-sprite-limit block; cartridge_test's option checks.
- M12 added: `game_title_test` (file names -> titles and tags), host_test's
  data-folder block (saves/states/screenshots per system, import by copy, once,
  a non-ASCII folder end to end), `library_test` (Qt, no window: scan, header
  skipped in hashes, duplicates as one game, renames keep play time, missing
  files and offline/removed folders, opened files, favorites, hidden, search,
  sort, snapshots as new URLs, texts, a scan cancelled by destruction),
  qt_shell_test's library block (the real window: empty state, Enter plays,
  game keys off in the library, F5 into states/nes/, Ctrl+L back, play time and
  a 256x240 snapshot, replay after close, settings remembered, Ctrl+F search,
  Esc clears). Its Enter-to-play mutation is killed.
- M11 added: `sdl_io_test` (SdlAudio open/queue/clear/reopen and SdlGamepads
  against real SDL with the dummy audio driver), `qt_shell_test` (the real
  Main.qml + Backend headless: offscreen platform, software scene graph; a game
  loaded, the window grabbed and every sampled NES pixel compared exactly with
  the emulator's frame at 3x; picture_rect() maths incl. 150% screens; Qt key
  mapping incl. Right Shift; keys through the view, focus loss, Tab
  fast-forward, shortcuts 1-4/F5/F8/M/P, the error path). Its mutations
  (linear filtering, no re-upload, dropped key-up) are all killed.
- M10 added: patch (CRC32 check value, IPS records/RLE/growth/truncation/damage,
  BPS all four commands incl. overlapping target copy, negative offsets,
  multi-byte numbers, every checksum), common (state-file round trip, thumbnail
  from the display size, damage; registry signature > extension > nothing, ties
  to the first), testcore (the test console through the interface only),
  host (the App with the real registry and both cores: detection, switching
  systems and audio rates, pacing at 50 Hz, core options, hi-res display size,
  analog input, two save files, states across systems, patches, threaded mode),
  emu_thread (inline determinism; real thread: whole frames only, calls run on
  the worker between frames, pacing). ThreadSanitizer: clean on emu_thread_test
  and host_test (run by hand: g++ -fsanitize=thread ...).
- 18 unit-test programs: archive, resampler (sample counts, DC gain, pass band,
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
  `nes/tests/roms/blargg4/<suite>/` (M9: one subfolder per nes-test-roms suite,
    rom_singles flattened into it; 45 tests): apu_reset 6, apu_test 8,
    blargg_ppu_tests_2005.09.15b 5, cpu_dummy_reads 1, cpu_dummy_writes 2,
    cpu_exec_space 2, cpu_reset 2, dmc_dma_during_read4 5, instr_misc 4,
    oam_stress 1, ppu_read_buffer 1, read_joy3 thorough_test 1,
    sprdma_and_dmc_dma 2, sprite_overflow_tests 5.
    Not registered, on purpose: dmc_tests/* (they play sounds to be judged by
    ear; no machine-readable result), read_joy3 count_errors* (they only count
    DMC/controller conflicts, which hardware has too), read_joy3 test_buttons
    (interactive). ppu_sprite_hit (newer format) was not in the user's copy.
  Tests are skipped if the folders are missing.
- Result protocols: $6000 (blargg_runner); "Passed"/"Failed" on screen
  (screen_runner); a result code or CRC on screen: screen_runner --expect TEXT
  (repeatable: any one passes). Accepted values come from each ROM's readme or
  source: the 2005 PPU tests print "$01"; dma_2007_read accepts 159A7A8F or
  5E3DF9C4 and double_2007_read 85CFD627/F018C287/440EF923/E52F41A5 (the right
  one depends on the console's CPU/PPU alignment). sprdma_and_dmc_dma has no
  readme in the collection; its hardware tables (published by two independent
  emulator projects, identical): 527 528 527 528 527 526 525 526 525 526 525 526
  525 526 525 526 and (_512) 525 526 525 526 524 525 526 527 527 528 526 527 527
  528 527 528. Nukora matches both row for row.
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
  M10: 42 mutants (patching, registry, state files, NES port, input mapper,
  App, emulation thread): all killed after adding tests for BPS SourceRead
  position / negative offsets / multi-byte numbers / which check rejects, a
  registry tie, and "threaded mode really is active after a (failed) load".
  M9: 21 mutants of the accuracy fixes: 16 killed by unit tests, 4 more only by
  the M9 ROMs (DMC-inside-OAM-DMA arbitration, halted-read side effects, the
  overflow scan's step cost), 1 equivalent (overflow_dot_'s fire-once reset is
  redundant with the reset at dot 65; kept as a guard). The overflow delay
  passes 3.Timing for 0-3 dots; the chosen 1 is the hardware's write half.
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
- DMA unit (`Cpu::run_dma`, M9; nesdev wiki "DMA"): OAM DMA and DMC fetches
  halt the CPU at its next READ cycle (writes cannot be halted); every halted
  cycle repeats that read with its side effects. Get cycles = even cycle index
  (`Bus::cycles()` before the cycle begins), put = odd. OAM: halt, align if
  needed, 256 get/put pairs (513/514). DMC: halt, dummy, align if needed, get.
  A DMC reload (buffer emptied) is due on the next put cycle -> 4 cycles; a load
  ($4015 enable, empty buffer) on the get cycle among the 3rd/4th after the
  write -> 3 cycles. Inside OAM DMA the OAM cycles pay off the DMC's halt and
  dummy, its get displaces an OAM get, OAM realigns: usually +2 (+1 / +3 at the
  very end, which falls out of the loop). The writing instruction's interrupt
  poll stands; DMA runs before an interrupt sequence's first read.
- DMC timer runs on APU cycles (every other CPU cycle, like pulse/noise), so
  its fetches land on a fixed parity.
- Controller ports: the 4021 is clocked when the read enable is released, so a
  run of reads on consecutive cycles (DMA halt cycles on `LDA $4016`) sees one
  bit and costs one clock (dma_4016_read: exactly one extra bit). Implemented as
  an owed shift applied before the port's next separate read; a strobe clears it.
- $2007 reads less than 6 dots after the previous effective one (consecutive
  CPU cycles, e.g. `LDA $20F7,X` page-cross dummy + real read) are ignored and
  return the open-bus latch. Hardware varies with CPU/PPU alignment; this is one
  of its documented outcomes and keeps DMC-halt reads 6 dots apart effective.
- PPU position starts at (0,0) at power-on; the 7 reset cycles put it at (0,21),
  matching nestest.log's PPU column (read from the real PPU).
- PPU open-bus latch: per-bit refresh; a bit refreshed with 1 decays ~600 ms
  later (3,221,591 dots). $2002 drives bits 7-5, $2004 all, $2007 palette bits 5-0.

## Renderer (nes/core/ppu.cpp)
- Per-dot background pipeline (16-bit shifters, fetches at the hardware dots,
  coarse-X/fine-Y increments, t->v copies at 257 and 261/280-304), odd-frame skip.
- Sprites: evaluation in ONE step at dot 65 (incl. the buggy overflow scan), but
  the overflow flag is raised at the dot the hardware's scan gets there: 2 dots
  per entry checked, 6 more per in-range entry copied, +1 (write half): e.g. 9
  sprites on a line -> dot 130. 8 output units, lowest slot wins. Fetches in dots 257-320 are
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
- `frontend/*.cpp` is SDL- and Qt-free and fully tested. `Session` (session.*,
  M11) is a game being played, independent of any UI: core choice through the
  registry, patches, battery saves per persistent region, save states,
  screenshots, sound pumping with rate control, fast-forward x4, pause, core
  options and (optionally) the EmulationThread; it reports via on_message /
  on_error (possibly from the worker thread). It writes to an `AudioOutput`
  (audio_output.h; must be thread-safe). `App` is the SDL program's loop over a
  Session: events, hotkeys, title, presentation, pacing, slot. Also
  `InputMapper` (keys and pads -> Roles; keyboard and pad 0 -> port 0, pad N ->
  port N; opposite directions cancel; analog axes; a centred stick follows the
  D-pad), `FramePacer` (bounded catch-up), `EmulationThread`, `write_bmp`,
  `cores.cpp` (the one place listing every core). `Platform` (events incl.
  PadAxis, present(VideoFrame), clock, sleep, title, fullscreen, errors) is an
  AudioOutput too.
- `frontend/sdl/`: `SdlAudio` (queue API, no window) and `SdlGamepads` (game
  controller API, no window; `poll()` pumps SDL's queue itself, `translate()`
  for a program that pumps it) form the library `nukora_sdl_io`, shared by both
  programs. SdlGamepads tells SDL not to install signal handlers when there is
  no SDL video (else Ctrl+C would become an unread SDL_QUIT). `SdlPlatform` +
  `main.cpp` are the SDL program (`nukora`, `-DNUKORA_BUILD_FRONTEND=ON`).
- `frontend/qt/` (M11, `-DNUKORA_BUILD_QT=ON`, program `nukora-qt`): a static QML
  module "Nukora" (library `nukora_qt_ui`, imported with Q_IMPORT_QML_PLUGIN) with
  `Backend` (QObject over a threaded Session; a 2 ms PreciseTimer polls SDL
  pads, pushes input, runs upkeep; new frames are fetched as soon as the
  worker reports them (Session::on_frame, queued to the GUI thread); session
  messages are re-posted to the GUI thread; **display sync**, below), `EmulatorView` (QQuickItem: the
  frame becomes a texture via createTextureFromImage + QSGImageNode, nearest
  filtering, rect from `picture_rect()`: centred, display shape, whole
  *physical* pixels unless integerScale is off; it holds the keyboard focus and
  feeds game keys to the Backend), `qt_keys.h` (Qt key -> Key; Right Shift
  told apart by native scan code: 0x36 Windows, 62 X11, 0x3C macOS VK), and
  `Main.qml` (ApplicationWindow, menus that show their keys, window-wide
  Shortcuts for the hotkeys, DropArea, FileDialog, MessageDialog for errors,
  toasts, Controls/About dialogs; the custom menu items strip the `&`
  mnemonic markers that the standard items hide). Style: Fusion unless QT_QUICK_CONTROLS_STYLE
  is set. QML is compiled at start-up (NO_CACHEGEN): qmlcachegen's C++ trips
  -Wshadow. Pads are ignored while the window is inactive; focus loss releases
  everything. Only APIs present in Qt 6.4 (the sandbox) and 6.12 (the user's).
  Windows: windeployqt runs after each build of nukora_qt; the test is built into
  its own folder (frontend/qt/tests/<config>) and gets Qt's bin folder on PATH via
  ENVIRONMENT_MODIFICATION. (In nukora-qt's folder it picked up windeployqt's
  trimmed Qt: "Could not find the Qt platform plugin offscreen".)
- Bindings: keyboard arrows/WASD, X=A, Z=B, V=X, C=Y, Q=L, E=R, Return=Start,
  RShift=Select. Pad by position: South=B, East=A, West=Y, North=X (SNES
  layout), shoulders L/R, triggers L2/R2 (> 8000), stick clicks L3/R3. The NES
  pad takes A from {A, X} and B from {B, Y}, so all four face buttons work as
  before M10.
- Threaded mode (`--threaded`, experimental, off by default): the console runs
  on an EmulationThread paced at its frame rate; the UI thread handles events,
  pushes input, presents the newest frame from a triple buffer. Everything that
  touches the console goes through EmulationThread::call() (runs on the worker
  between frames; inline when no worker). Loading stops the worker, loads, and
  restarts it. Audio is pumped on the worker. This is the model Qt will use.
- Display sync fix (user: SMB dropped to a steady 44-46 fps on a 180 Hz screen
  after taking damage, until alt-tab): ticks were counted per present,
  assuming one refresh each; presenting 3 of every 4 refreshes (135/s) gave
  135 / 3 = 45 fps. Now frames_for_vsync() takes the refreshes that really
  passed (dt x Hz, snapped to whole refreshes within 0.25), so missed ones are
  caught up (at most 3 frames per present); and if presents keep missing
  refreshes (mean interval > 1.5 refreshes) sync steps aside for the clock,
  coming back when they follow the screen again (not latched).
- Packaging: the zips used to be dated +3 hours (touch -d '+3 hours'), which
  made every VS project re-run CMake during builds (inputs newer than the stamp)
  and, with --parallel, run it concurrently: the user's MSB8066 / Qt
  configure_file error even from a fresh build/. Zips now keep real times.
- MSB8066 "Custom build for frontend/qt/CMakeLists.txt" + a Qt 6.12
  configure_file error (QtPublicWindowsHelpers.cmake:120, the per-exe manifest)
  when the user built with --parallel over an existing build/ after the
  CMakeLists changed: VS projects re-ran CMake concurrently (the log shows one
  failed and one successful re-run). Remedy: configure first, then build;
  a second build gets past it. (Diagnosed from the log; not reproducible here.)
- Build time (user: 10-20 min on Windows): the VS generator built one project at
  a time and one file at a time; ~450 files (SDL's ~300 from source). Now /MP
  (top-level add_compile_options, before SDL and rcheevos are added, so they
  get it too) and `--parallel` in the instructions; NUKORA_BUILD_TESTS=OFF skips
  every test program. A tests-off build of both programs takes 45 s on the
  sandbox's 2 cores (installed SDL). Rebuilding no longer needs a fresh build/.
- Controls drawings (third set, from the user, Wikimedia Commons):
  "Nes controller.svg" by Fant0men (CC BY-SA 3.0) and "SNES controller.svg"
  by Open Clip Art user DhulKarnain, uploaded by Drilnoth (CC0). Cleaned by a
  one-off script into frontend/qt/art/ (NES: Nintendo logo and Illustrator's
  private data removed; SNES: cropped, Inkscape flowRoot text turned into SVG
  text, which Qt SVG cannot draw otherwise); each file says where it is from,
  its licence and the changes in a comment. BY-SA covers the changed NES
  drawing (the file), not the code: nothing is derived from it but button
  coordinates. Credited in Help > Credits. ControllerMap.qml shows them as
  Images (Qt SVG, so Qt6::Svg is linked: windeployqt then ships the SVG image
  plugin) with a per-controller table: button centre in the drawing's
  coordinates, highlight size, box side (top/bottom/left) and position. The
  Controls page picks NES or SNES (the running game's console at first).
  Earlier drawings (Alex Martynov's, Nukora's own) are gone.
- M13 follow-up (user's visual requests):
  - Settings say less: short labels, explanations moved to tooltips; Controls
    is ControllerMap.qml, the controller drawing (now the Commons ones, above)
    with each button's binding in a box joined to it
    (Keyboard/Gamepad tabs, × clears, "All buttons" shows the full list);
    pad buttons get short names (pad_button_short). Property names in a
    Control must not collide with Control's own (left/right/... are FINAL).
  - Icon: frontend/qt/icons/nukora.png (window icon, a QML module resource) and
    nukora.ico (the .exe, via nukora.rc on Windows), both made by
    tools/make_icon.py from any square PNG; the current one is a stand-in "N".
  - Unlock card (AchievementCard.qml): badge, title, description, points, top
    right for 5 s, queued; Achievements::unlocked(...) replaces the toast.
    Badges are files in <data>/badges/ (see "Achievement badges as local
    files"; the earlier shared disk cache was unsafe and is gone).
  - Screenshots page (screenshots.*, ScreenshotsPage.qml): every PNG/BMP under
    <data>/screenshots/, newest first, any system; viewer with Copy (clipboard),
    Show in folder, Delete (only inside the screenshots folder). The window
    shows Library | Screenshots tabs whenever no game runs.
  - Achievements in the library: schema 4 table ra_achievements (each game's
    list as last seen in play: badges, unlocked, unlock time), kept by the
    Backend on every progress change; rows show the 5 newest badges + "+n";
    right-click "Achievements..." opens the stored list (no game, offline).
- M13 stages 2-4:
  - Names and box art (frontend/qt/metadata.*): libretro-database's No-Intro DAT
    per system (raw.githubusercontent.com/libretro/libretro-database/master/
    metadat/no-intro/<System>.dat, ~3 MB for the NES, cached 90 days in
    <data>/databases/). Its ".unh" entries carry the SHA-1 of the headerless
    data = the library's hash, so games are named exactly (games.db_name,
    schema 2; titles come from db_name when known). Box art from
    thumbnails.libretro.com/<System>/Named_Boxarts/<name>.png, else the same
    files at raw.githubusercontent.com/libretro-thumbnails/<System with _>/master/...
    (thumbnails.libretro.com is blocked in the sandbox; the GitHub copy and the
    DAT were verified live). Name = db_name else file stem; &*/:`<>?\|" -> _.
    Saved as <data>/boxart/<hash>.png (boxart_state 1), none found -> state 2,
    retried after 30 days; network failures are retried at the next start.
    4 downloads at a time, debounced after library changes; off with the
    "library/downloadArt" setting. Tests use file:// folders as servers.
  - Cheats (frontend/cheats.*): Game Genie (6/8 letters, decoded per the
    nesdev wiki; SXIOPO = $91D9:AD) -> Console::set_read_patches (NES: Bus::read
    on $4020+, an empty vector costs one check); "AAAA:VV" -> RAM write after
    every frame when the address is in a mapped region (generic), else a read
    patch; "AAAA?CC:VV" read patch with compare. Session::set_cheats; a load
    clears them; the Backend re-applies the library's enabled cheats per game
    (cheats table, schema 3) at load and on every change.
  - Mods: IPS/BPS copied to <data>/mods/<hash>/, mods table (enabled,
    position); Session::set_load_patches applies them in order after the
    beside-the-game patch; the Mods dialog offers a restart.
  - RetroAchievements (frontend/qt/achievements.*): rcheevos v12.5.0 via
    FetchContent (or NUKORA_RCHEEVOS_DIR), built as a C library from src/*.c,
    rapi, rcheevos, rhash (not rc_libretro.c), RC_CLIENT_SUPPORTS_HASH.
    Softcore only (hardcore off: the server downgrades unknown clients, and
    approval needs 6+ months public, a privacy policy, a unique user agent
    "Nukora/x.y.z (OS ver) nes/x.y.z" + rcheevos' clause). Memory: the core's
    mapped regions, NES RAM mirrored below $2000, unmapped reads 0; background
    memory reads off, so rc_client finishes loading a game during a frame.
    doFrame per emulated frame via Session::each_frame (EmulationThread's
    per-frame hook, fast-forward frames included); server calls from the
    emulation thread are posted to the GUI thread (QNetworkAccessManager); no
    HTTP answer -> RETRYABLE_CLIENT_ERROR. Events -> toasts. Login token (not
    the password) in settings.ini (achievements/user, /token); an expired or
    invalid token is dropped. Off while mods (or a beside patch) change the
    game; reset and state loads call rc_client_reset; rc_client_idle each
    second while paused. achievements_test runs a fake server (rcheevos' JSON
    forms) against the real NES core: unlock at RAM $10 = 90, reported h=0.
- M13 stage 1: `png.*` (no dependency: deflate with LZ77 hash chains + fixed
  Huffman codes, per-row best PNG filter; NES shots ~3-15 KB), verified in
  png_test by an independent inflate written from RFC 1951 and by QImage.
  `keys.h` lists every key/pad button once (X-macro ENTRY(enumerator, label);
  never name the macro parameter X: the key X would be substituted) with ids
  for the settings file. `Bindings` (input_map.h): per button role, keyboard
  keys (port 0) and pad buttons (all pads); text "Role=Key,Key|Button;..." that
  falls back to defaults for missing roles and skips unknown names. Qt
  translates Qt keys as printed (AZERTY "A" binds as A; Ctrl/Alt/Shift
  sides by native code per OS), SDL by HID scan code (physical). Backend's
  capture: a qApp event filter during capture (keys before items and
  dialogs), pad buttons via padEvent(); Nukora's own keys are refused by a list
  (with the modal settings dialog open, window Shortcuts do not fire, so they
  would otherwise be bound and then lost to the shortcut). Session volume
  scales samples (0-100). SystemInfo::pixel_aspect (NES 8/7) drives the view's
  TV shape (whole pixels vertically, 8/7 as wide). EmulatorView's property is
  `smoothPixels` (QQuickItem already has `smooth`).
- Data folder (M12): `default_data_dir()` (frontend/paths.*): NUKORA_DATA_DIR, else
  %APPDATA%\Nukora / ~/Library/Application Support/Nukora / $XDG_DATA_HOME or
  ~/.local/share/Nukora (= Qt's AppDataLocation with no organization name; the Qt
  shell sets none on purpose). Both programs run Session with `organized`:
  saves/<system id>/, states/<system id>/, screenshots/<system id>/, files named
  after the ROM's stem (renaming a ROM detaches its saves, as in most
  emulators). `import_beside_game` copies <stem>.<ext> and <stem>.state1-9 from
  beside the ROM when the data folder has none (copy, never move). All paths
  are UTF-8 std::strings converted with utf8_path()/utf8_string() (MSVC would
  read a plain std::string path in the ANSI code page: "Jeux vidéo" broke).
  `--data-dir DIR` in both programs. Session::close() ends a game without
  loading another (the Qt shell's "back to the library").
- Library (M12, frontend/qt/library.*, game_list_model.*, LibraryPage.qml):
  SQLite through Qt SQL (QSQLITE ships with Qt; windeployqt copies
  sqldrivers/) in <data>/library.sqlite3, PRAGMA user_version 1. Tables:
  folders(path); files(path, folder ('' = opened directly), size, mtime, hash,
  crc32, system); games(hash, system, added, favorite, hidden, snapshot_time);
  sessions(id, hash, started, seconds). Identity: SHA-1 (+ CRC32 kept for
  game databases later) of the file minus `CoreEntry::header_size` (NES: the
  16-byte iNES header, as No-Intro counts). A file is re-hashed only when its
  size or mtime changed. Scans run on a std::thread and are applied on the GUI
  thread in one transaction; a folder that is missing (unplugged drive) keeps
  its files; removing a folder drops its files but play time stays with the
  hash. Titles are computed from the current file name each time
  (`clean_title`, frontend/game_title.*: (...)/[...] groups -> tags, ", The" ->
  "The ..." for a few languages' articles, underscores -> spaces in one-word
  names). Watch out: a null QString binds as SQL NULL (opened files' folder is
  bound as "" for that reason). The model sorts favorites first in every
  order (name / last played / time played / recently added), filters
  (search in title, tags, system; favorites only; hidden shown on demand) and
  formats "3 h 12 min", "Yesterday"...; snapshot URLs carry ?v=<time> so QML
  reloads a new one. Backend: recordFile() + beginSession() at load; real time
  while running and not paused (a stall counts at most 1 s), written every 30
  s and at the end; snapshot (PNG at the display size) after 2 min of play and
  on leaving after 30 s (Options, shortened in tests). Settings (settings.h):
  QSettings INI in <data>/settings.ini: window size/maximized, integer scaling,
  mute, slot, library sort and filters. The Qt window shows the LibraryPage
  (a Pane, in a Loader) whenever no game runs; game-only shortcuts are
  disabled there; Ctrl+L closes the game.
- Display sync (M11 fix after the user found the Qt shell choppy at "60 fps"):
  with three clocks (the worker's 60.0988 Hz, a GUI poll, the screen's vsync)
  frames landing near a vsync boundary were shown twice or skipped. Now the
  window's frameSwapped (render thread, DirectConnection) ticks the
  EmulationThread: `frames_for_vsync()` gives exactly 1 per refresh when the
  rates are within 0.4% (the audio rate control, up to 0.5%, absorbs the
  0.16% of 60 Hz vs 60.0988), else spreads frames (144 Hz: 60 of every 144
  refreshes get one). It only switches on after 30 presents one refresh apart
  (needs continuous refreshing: the view marks its node dirty every sync and
  the Backend asks for a refresh after every present while a game runs), off
  while paused, and off for good if presents come faster than 0.8 x the
  refresh (no vsync). Never with the software renderer. The EmulationThread
  falls back to its own clock when no tick comes for 1.5 periods (minimized
  window), runs at most 2 queued ticks back to back, and on Windows raises the
  timer resolution to 1 ms (timeBeginPeriod, winmm) for its waits.
- Only `frontend/sdl/` touches SDL2, only `frontend/qt/` touches Qt. Since M11
  the sandbox has real SDL 2.30 and Qt 6.4 (apt), so both programs are built
  and run headless there (SDL dummy drivers, Qt offscreen); `make
  sdl-syntax-check` (against `tools/mock_sdl/SDL.h`) remains for quick checks.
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
- DMC fetch = the DMA unit's job (see Timing model: DMA unit); reload 4 cycles,
  load 3, +2 inside OAM DMA.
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
- `common/` (library `emu_common`): types, `Archive`, `Resampler`, and the
  Console interface v2 (`console.h`): SystemInfo (id, name, extensions);
  VideoFrame with pitch and a display size (a core that doubles its resolution
  keeps the display size); frame_rate(); audio with rate scale; ports ->
  devices -> inputs, each input naming the Roles that drive it (the frontend's
  virtual controller: D-pad, A B X Y, L R L2 R2 L3 R3, Start, Select, two
  sticks), InputState = one s16 per input; plug()/plugged(); memory_regions()
  (live views; persistent ones are battery saves kept as "<game>.<ext>";
  mapped ones carry the CPU address, for achievements and debuggers);
  options() / set_option() (generic choices, e.g. NES "mmc3_irq"); save_state.
  `core_registry.*`: CoreEntry {info, probe (0 no / 1 extension / 2 signature),
  create}; detect() picks the highest, ties to the first registered.
  `state_file.*`: "NUKORASTAT" header (format 1, system id, unix time, RGB
  thumbnail <= 128x128 from the display size) around a core's payload.
  `patch.*`: CRC32, IPS (incl. RLE, truncation), BPS (all checksums checked).
- `testcore/`: the test console (see testcore.h), registered as "test" /
  ".ntest". It exists so the interface cannot quietly become NES-shaped.
- `nes/core/`: `Cpu` (per-cycle bus accesses; each access = begin/end cycle),
  `Bus` (decode + clock + NMI/IRQ lines + DMA request), `Ppu`, `Apu`,
  `Cartridge`/`Mapper`, `Nes` (Console impl), `trace`.
- Mappers (`nes/core/mappers/`): `Mapper` base has banking helpers that wrap
  modulo the memory size; optional services are opt-in flags: `wants_cpu_cycles`
  (FME-7 counter), `wants_ppu_address` (MMC3 A12). Revision switches live in
  `MapperOptions` (`Nes::mapper_options()`, or the generic option "mmc3_irq";
  take effect at the next load). Files: nrom,
  simple_mappers (2, 3, 7, 11, 28, 34, 66, 78, 180), mmc1, mmc2 (9, 10), mmc3
  (4, 118), fme7 (69; the 5B sound is not emulated).
  Mapper details learned the hard way: MMC1 ignores the second write of a
  read-modify-write (consecutive cycles); mapper 34 is BNROM with CHR RAM and
  NINA-001 with CHR ROM (or submapper); mapper 78 defaults to submapper 3 (Holy
  Diver, H/V mirroring); mapper 28 (Action 53): in the single-screen modes the
  page is mode-register bit 0, and bit 4 of a write to register $00/$01 updates
  that bit (found by experiment against Holy Mapperel); power-on state must make
  the reset vector reachable.
- Battery saves: persistent `memory_regions()`. `Nes` reports "ram" (2 KB,
  $0000) and "prg_ram" ($6000; persistent, ext "sav", when the header's battery
  bit is set). `App` keeps each as `<rom stem>.<ext>` (in `data_dir` if set,
  else beside the ROM), written via a .tmp file + rename only when changed. A
  shorter file fills the start; a larger one is ignored with a message.
- Components raise interrupts via the Bus; the CPU pulls them. Nothing holds a
  CPU pointer. The Ppu owns its framebuffer (heap, 256x240 0x00RRGGBB; not saved
  in states). Save state format version 5 (rom hash checked; 4 = APU channels,
  5 = M9 timing state: DMC due cycle, APU cycle count, controller run state,
  overflow dot, last $2007 read).

## Known gaps / TODOs
- M13 leftovers: no leaderboard UI beyond toasts; no rich presence display;
  achievements' progress indicators are not shown; hardcore needs RA approval;
  no cheat database (codes are typed); box art only (no title screens/snaps
  from libretro); the SDL program has none of the M12/M13 Qt features except
  the data folder, PNG screenshots and cheats-free play.
- M12 leftovers: no grid view; no box art (M13, libretro-thumbnails by
  No-Intro name, needs a DAT for names); no game database (titles come from
  file names); archives (.zip) are not scanned; the list model is reset on
  every change (fine for thousands of games; selection jumps to the top after
  a favorite toggle); folders are rescanned at start-up and on demand, not
  watched; a patched game (.bps beside it) counts as the original game.
- M11 leftovers: no recent-files list, no key/pad remapping UI,
  no gamepad hotkeys; a new texture is created per frame (fine at NES sizes;
  revisit for SNES hi-res). Display sync is verified only by unit tests and
  simulated presents in the sandbox (no GPU/vsync there): the user's screen is
  the real test. The SDL program stays as the fallback and test bed.
- M10 leftovers: no UI for choosing what is plugged into a port (the interface
  has plug(); the SDL frontend always uses device 0); no per-game options file
  (only --set on the command line); threaded mode is opt-in until tried on real
  machines; the NES pixel-aspect (8:7) option still absent.
- Frontend TODO: screenshots as PNG (not JPG: lossy artifacts ruin pixel art; needs a small
  PNG/deflate writer, no zlib dependency), no rewind, no config file, no debugger views, no 8:7 pixel
  aspect option.
- APU: no expansion audio (VRC6, Sunsoft 5B, MMC5, N163), NTSC tables only. Not
  modeled: DMC DMA aborts ($4015 disable timing, the "unexpected reload" of late
  2A03G/H), the aliasing of a $4016 read to $4017/$4015 during DMA. No audio
  while fast-forwarding (by design), no volume control beyond mute.
- License: MPL 2.0. Every .cpp/.h starts with the 5-line `// Copyright (c) 2026
  Nukora ...` notice (CMakeLists.txt, Makefile, .py: same text with `#`). New files
  must get it too; gen_palette.py emits it into palette.h.
- PPU: sprite evaluation is computed in one step (only the overflow flag's
  timing is modeled; a game rewriting OAM mid-evaluation would differ);
  $2004/$2007 behaviour *during rendering*
  (OAM access, v glitches) not modeled; PPUMASK write latency not modeled; the
  ~29658-cycle register warm-up after reset not modeled; NTSC only (no PAL/Dendy).
- Unstable unofficial opcodes (XAA $8B, LXA $AB, SHA/SHX/SHY/TAS) use the
  common emulated behaviour; blargg excludes most of them.
- Save states are host-endian. Power-on CPU RAM is zeroed (real HW is
  unspecified); power-on palette RAM is blargg's console's leftovers
  (power_up_palette), likewise one real possibility among many.
- Boards without RAM logic (mappers 2, 3, 7, 11, 28, 34, 66, 78, 180) get plain
  RAM at $6000-$7FFF whenever the header gives the cartridge any (iNES 1.0:
  always 8 KB), as NROM already did; NES 2.0 "no RAM" stays open bus.
- Mappers outside the list above are a clean "mapper N is not supported yet" error.
  No MMC5, VRC*, Namco 163, expansion audio. MMC3 IRQ revision is a global option,
  not chosen per game (NES 2.0 submapper is not consulted for it).

## Environment (user's machine)
Windows, MSVC/Visual Studio generator (multi-config), project path contains
spaces (OneDrive). Qt 6.12.1 (MSVC 2022 64-bit, online installer) at
`C:\Qt\6.12.1\msvc2022_64`: pass it as `-DCMAKE_PREFIX_PATH`. Consequences: use CMake, not the Makefile (POSIX-only);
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
    # Windows, the Qt shell:
    #   cmake -B build -DNUKORA_BUILD_QT=ON -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64"
    #   cmake --build build --config Release --parallel ;  build\frontend\qt\Release\nukora-qt.exe
    #   (--parallel: projects at once; /MP: files at once (MSVC + VS generator). NUKORA_BUILD_TESTS=OFF: no tests.)
    #   (building only --target nukora_qt leaves qt_shell_test unbuilt: ctest says "Not Run")
    # Windows / any generator (primary). To also build the SDL program:
    #   cmake -B build -DNUKORA_BUILD_FRONTEND=ON   (downloads+builds SDL2 unless it is installed)
    #   cmake --build build --config Release --target nukora ;  build\Release\nukora.exe game.nes
    # Windows / any generator, tests only:
    cmake -B build
    cmake --build build --config Debug
    ctest --test-dir build -C Debug --output-on-failure
    cmake -B build -DEMU_SANITIZE=ON        # GCC/Clang only
    # POSIX sandbox: make test   (or pip-install cmake and use the commands above)
    # Mutation testing: a throwaway script applied exact-text mutations, rebuilt,
    # and ran the unit tests (not kept in the repo; the mutation list is described
    # under Tests).

## Achievement badges as local files (post-M13 fix)
The previous round gave each QML network manager its own QNetworkDiskCache on one
shared folder (not safe: Qt image loading uses several managers on several threads),
so badges sometimes went missing. Now Nukora saves badges itself: `Library::storeAchievements`
asks (`badgesWanted`) for any badge not in `<data>/badges/`, `Metadata::fetchBadges`
downloads them (`.part` then rename), and `Library::localBadge` maps a badge URL to its
file for the library rows, both Achievements lists and the unlock card. The cache
factory (`network_cache.h`) is gone; `<data>/cache/network` can be deleted.
Root cause of the missing achievements, found after: `Achievements::stopGame`/`startGame`
unloaded the rc_client game and emitted `progressChanged` while `gameActive()` was still
true, so Backend's keep-the-list handler stored an empty list over the game's list on
every close or game switch ("0 of 0" in the library). Now the game stops reading as
active before its list is unloaded, and Backend never stores an empty list.

## SNES plan (agreed with the user after v0.4.0-alpha)
Decisions: PPU = scanline renderer with catch-up (render the line up to the
current dot before a mid-line register write); the SPC700 IPL ROM embedded,
coprocessor firmware (DSP-n, Cx4, ST01x) supplied by the user like games;
PAL (50 Hz) from M15; controller drawings as above.
Architecture: master-clock scheduler (21.477 MHz NTSC), the CPU drives and
the PPU catches up; the APU on its own 24.576 MHz clock at the real ratio,
caught up on every $2140-$2143 access and at least once a scanline. Console
interface v3: frame size can change per frame (256/512 wide, 224/239/448/478
high). Cheats/patches: 24-bit addresses (PAR, SNES Game Genie). Input: 12
buttons (roles X, Y, L, R already exist). RA console 3 (WRAM + SRAM mapped).
A speed benchmark from M15 on.
Milestones: M14 65C816 (SingleStepTests) · M15 5A22 system (map, LoROM/HiROM/
ExHiROM, SRAM, scheduler, NMI/IRQ/timers, mul/div, DMA/HDMA, auto-joypad,
PAL) · M16 SPC700 + IPL + timers + port sync · M17 S-DSP (+ .spc player) ·
M18 PPU 1 (modes 0-6, sprites, windows, colour math) + frontend: first games
· M19 PPU 2 (Mode 7, hi-res, interlace, mosaic, offset-per-tile, mid-line) +
compatibility · M20+ coprocessors (SuperFX, SA-1, DSP-n, S-DD1, Cx4, SPC7110,
ST01x, OBC1). Test ROMs: SingleStepTests 65816/spc700, gilyon snes-tests,
PeterLemon, undisbeliever (GitHub, reachable from the sandbox); blargg SPC
tests from the user.
Re-planned in M18: Mode 7, hires, interlace, mosaic, offset-per-tile and the
mid-line catch-up all landed in M18, so M19 is compatibility: commercial games
on the user's machine, the PPU's finer timing (see M18's "not modelled"), the
SNES Game Genie, speed.

## SNES compatibility (M19)
- The user played A Link to the Past (to the first heart container) and Super
  Mario World: no issues (the Lamp achievement was the set's own rule).
- While the PPU draws, it owns the address lines of CGRAM and OAM:
  - CGRAM ($2122 writes, $213B reads) on visible lines with the display on,
    H 88-1095: the index of the last pixel drawn (Ppu::cg_beam_, kept by
    compose(); per layer, Line::bg_cg holds each pixel's index; direct colour
    counts as 0). The CPU's own address still advances.
  - OAM ($2104 writes, $2138 reads) with the display on and V < vdisp (line 0
    too: it evaluates line 1): dots 0-255 the sprite under evaluation
    ((first + dot/2) * 4), later the high table ($200 + (dot-256)/2). Games
    write OAM in vblank; the test harness now forces blank around its own
    OAM writes, as it already did for VRAM.
- Sprites are evaluated on the line before: after INIDISP ends a forced
  blank on line v-1 at H >= 88 (or on line v itself), line v has none.
- Not done (no game seen needing them; NOTES M18 "not modelled" otherwise
  stands): the PPU's fetch pipeline within a line, VRAM reads during display,
  the INIDISP/SETINI early-read glitches and the 5A22 v1 DMA/HDMA crash
  (undisbeliever's hardware-glitch-tests, chip-revision specific), the
  1-chip brightness delay (an analog effect).
- Tests: snes_ppu_test's three new blocks (CGRAM write mid-line lands on the
  drawn index, OAM write mid-line lands at the evaluated sprite (byte 404 at
  HTIME 128), sprites after display-on at line 100: none on 100 and 101, back
  on 102). Every CRC check unchanged.

## DSP-1 to DSP-4 (M21: snes/core/upd7725.*)
- One core for the four: the NEC uPD7725 runs the chip's own firmware (LLE),
  supplied by the player: <data>/firmware/dsp1b.rom (or dsp1.rom), dsp2.rom,
  dsp3.rom, dsp4.rom; 8 KiB each: 2048 24-bit program words then 1024 16-bit
  data words, little-endian. The Qt shell creates the folder at start; a game
  without its firmware is refused with the file name and the folder
  (Console::set_firmware_dir, set by Session before load; beside the game
  without a data folder). Which DSP: header chipset $03-$05 (high nibble 0),
  then the title (DUNGEON MASTER: 2, SD...GX: 3, TOP GEAR 3000 / TG3000: 4,
  else 1).
- Instructions: OP/RT (ALU on A or B with P from RAM/IDB/M/N; a move from 16
  sources to 16 destinations; DP low inc/dec/clear and high XOR; RP
  decrement; RT returns), JP (the flag/DP/RQM conditions, JMP, CALL), LD
  (16-bit immediate to a destination). M,N = K x L after every instruction
  (M = product >> 15, N = product << 1). Carry in from the other
  accumulator's flags; OV1/S1 as Mesen2/bsnes. 7.6 MHz, one instruction a
  cycle, run_until(master clock x 7.6 MHz / the master's frequency).
- The SNES side: SR (high byte; RQM bit 7) and DR (16 bits as two bytes with
  DRS, or 8 with DRC). Reading DR in the chip (move source 8) or writing it
  (destination 6) raises RQM. Maps (bank, address, SR bit): LoROM up to 1 MiB
  $20-$3F:$8000-$FFFF (A14); LoROM 2 MiB $60-$6F:$0000-$7FFF (A14); HiROM
  $00-$1F:$6000-$7FFF (A12); DSP-4 $30-$3F:$8000-$FFFF (A14); with the $80
  mirrors. Synced on every access and at line ends.
- A game's polling loop gives the chip a few instructions between seeing RQM
  and touching DR. The test harness waits ~40 master clocks per poll: polling
  every few clocks catches the firmware between raising RQM (on reading the
  command) and switching DR to 16 bits, which no real CPU loop is fast enough
  to do.
- Tests: snes_dsp1_test (needs dsp1b.rom in snes/tests/firmware/, git-ignored,
  not zipped; NUKORA_SNES_FIRMWARE elsewhere): command $00 multiply (5 cases
  against (a x b) >> 15), $04 triangle at 0/45/90/180 degrees (45: $2D41,
  $2D41), $08 radius of (300, 400, 1200) = 2 x 1690000 (the firmware's fixed
  point; snes9x's HLE doubles it too), the 2 MiB LoROM and HiROM maps, a
  missing or wrong-sized firmware, the console finding the file (and naming
  the folder when it cannot), a save state between parameters. ASan/UBSan
  clean. DSP-2/3/4 run the same core but are untested (no firmware here).

## ST010/ST011 (M27: the uPD96050, in snes/core/upd7725.*)
- F1 ROC II (ST010, 11 MHz) and Hayazashi Nidan Morita Shougi (ST011,
  15 MHz). Header chipset $Fx with $FFBF = $01; told apart by title ("MORIT"
  or "SHOUGI": ST011). Firmware st010.rom / st011.rom: 16384 24-bit program
  words then 2048 16-bit data words, little-endian (53248 bytes).
- The same class as the uPD7725, sized by the firmware type: PC 14 bits,
  RP 11, DP 11, data ROM 2048 words, data RAM 2048 words, 16-level stack.
  Jumps: 11-bit address, 2 bank bits (11-12), and bit 13 from the current
  PC; LJMP/LCALL ($100/$140) clear bit 13, HJMP/HCALL ($101/$141) set it;
  JMPSO ($000); JNSIAK/JNSOAK always taken (no serial device), as bsnes.
  DPL changes clear DP bits 8-10, as bsnes has it. The uPD7725's behaviour
  (and its save-state layout) is unchanged; the DSP-1 tests still pass.
- Boards: DR/SR at $60-$67(/$E0-$E7):0000-3FFF, SR at odd addresses; the
  data RAM at $68-$6F(/$E8-$EF):0000-7FFF, bytes of little-endian words,
  mirrored every 4 KiB. It is battery-backed: a persistent region "dsp_ram"
  (the .srm when the cartridge has no RAM of its own, else .dsp), kept
  through a reset.
- Protocol seen in the ST010 firmware: it puts TR in DR and waits (JRQM)
  for the SNES to take it; then it reads word $10 (command at $20, go flag
  bit 7 of $21), runs the command and clears the flag. Command $06 (signed
  16x16 multiply) answers the product shifted left once (the multiplier's
  M:N), as bsnes' low-level emulation gives it.
- Tests: snes_st01x_test (a uPD96050 program of its own: HJMP with bank
  bits, LJMP, HCALL/RT, RAM past 256 words, SNES access and mirrors, DR
  handshake, RAM kept through reset, the firmware named when missing; with
  the firmware: ST010 command $06, ST011 settling into its wait loop).

## CX4 (M26: snes/core/cx4.*)
- Mega Man X2/X3. Header chipset $F3 with $FFBF = $10. Firmware: cx4.rom
  (1024 24-bit words, little-endian: the data ROM; reciprocals, sines...;
  sha1 a002f4ef...) from the firmware folder, given through
  Snes::set_dsp_firmware; refused without it, naming the file.
- The HG51B169 as bsnes' HG51B (byuu), checked line by line against its
  source: 24-bit A, 48-bit multiplier, MDR/MAR bus port (registers $2E/$2F
  start a cartridge read/write with the ROM/RAM wait count; WAIT), ROM/RAM
  buffers, DPR, 16 GPRs ($60-$6F, mirrored $70-$7F), constants $50-$5F
  (the game's own table at ROM $32316 agrees), P (15-bit page), 8-deep call
  stack. Programs come from the cartridge (cache base + bank*512) into two
  256-word cache pages (lockable; $7F48 force-loads one); running off a
  page's end continues into page 1 at P, else halts.
- Opcodes by high byte: $00-$07 NOP; $08-$1B JMP (always/Z/C/N/V; bit 9
  far); $1C-$1F WAIT; $20-$23 NOP; $24-$27 SKIP V/C/Z/N (bit 0 = the flag
  value that skips); $28-$3B JSR (same conditions); $3C-$3F RTS; $40-$43 INC
  MAR; $48-$4F CMPR (reg/imm - A<<s); $50-$57 CMP (A<<s - reg/imm); $59 SXB,
  $5A SXW; $60-$63 LD A/MDR/MAR, reg and LD P, gpr; $64-$67 the same with
  imm; $68-$6A RDRAM byte, A; $6C-$6E RDRAM byte, DPR+imm (addresses >= $C00
  fold down by $400); $70-$73 RDROM A; $74-$77 RDROM imm; $7C/$7D LD PL/PH;
  $80-$9F ADD, SUBR, SUB (shift 0/1/8/16 in bits 8-9), MUL (signed 24x24;
  imm unsigned); $A0-$BF XNOR, XOR, AND, OR; $C0-$DF SHR, ASR, ROR, SHL
  (count > 24: 0); $E0/$E1 ST reg, A/MDR; $E8-$EE WRRAM; $F0-$F3 SWAP;
  $F8-$FB CLEAR; $FC-$FF HALT (X2's routines end with $FC00). Flags and
  the V of SUB as bsnes.
- SNES side, $00-$3F/$80-$BF:$6000-$7FFF: $x000-$xBFF the data RAM (so at
  $6000 and $7000), $xC00-$xFFF the I/O (so at $6C00 and $7C00): $7F40-$7F5F
  (DMA source/length/target, writing $7F47 starts it; cache page (writing
  $7F48 while halted loads it), base, locks; start bank and pc (writing $7F4F
  while halted starts the chip); wait states; $7F51 IRQ disable (1 also
  clears the IRQ line); ROM count; $7F53 halt; $7F55-$7F5C suspend, $7F5D
  resume; $7F5E clears the IRQ flag but not the line; reads of $7F53-$7F5F
  but $7F58/$7F5A: suspended | IRQ << 1 | running << 6 | busy << 7), $7F60-
  $7F7F vectors, $7F80-$7FAF/$7FC0-$7FEF the GPRs byte by byte. HALT sets
  the IRQ flag and the cartridge IRQ line unless disabled.
- While the chip has the bus (cache load, DMA, bus port), the SNES reads
  open bus from the ROM, except $00/$80:FFC0-FFFF, which read $7F40-$7F7F
  (the vectors it gives the SNES); the games wait in WRAM.
- Time: 20 MHz, converted to master clocks (NTSC rate); one clock an
  instruction, branches +2, cache (per byte)/DMA/bus with their waits. Runs
  behind the CPU, synced on $6000-$7FFF, on ROM reads and at each line's end.
- Tests: snes_cx4_test (its own program: every kind of instruction above,
  two pages, the bus port, HALT/IRQ, DMA, ROM blocking and vectors, mirrors,
  status, states; the test board waits in WRAM); snes_game_mega_man_x2 (the
  title's wireframe at frame 4700, when ROM and firmware are present).

## OBC-1 (M25: snes/core/obc1.*)
- Metal Combat: Falcon's Revenge. Header chipset $2x. 8 KiB of battery RAM
  (at least: a smaller header size is raised) at $00-$3F/$80-$BF:$6000-$7FFF;
  everything there is RAM, the registers included, except the ports:
  $1FF0-$1FF3 the selected sprite's 4 bytes (table + 4n), $1FF4 its 2 high
  bits (table + $200 + n/4, bits 2*(n%4); a write changes only that pair).
  $1FF5 bit 0: table at $1800 (else $1C00); $1FF6: sprite 0-127. At power-on
  the settings come from the RAM's $1FF5/$1FF6, read at the first access
  (the frontend copies the .srm in after power-on). As bsnes.
- Tests: snes_obc1_test.

## SPC7110 (M24: snes/core/spc7110.*)
- Header: $FFD6 = $F5 (or $F9 with the RTC), $FFBF = $00; map mode $3A
  ($2A after the speed bit) scores as HiROM; a >4 MiB ROM so marked is not
  ExHiROM (Far East of Eden Zero: 5 MiB).
- Maps: the first 1 MiB is the program ROM ($C0-$CF; $00-$0F/$80-$8F:8000+,
  HiROM style). The rest is the data ROM: $D0-$DF/$E0-$EF/$F0-$FF (and
  $10-$3F/$90-$BF:8000+) show the 1 MiB pages $4831/$4832/$4833 pick. $4834
  bits 0-1: the data ROM's size (1/2/4/8 MiB): addresses mirror within it,
  and below 8 MiB bit 22 reads 0 (as bsnes). Battery RAM (8 KiB) at
  $00-$3F/$80-$BF:$6000-$7FFF only while $4830 bit 7. $50:xxxx reads $4800.
- Decompression ($4801-$480C): $4804 looks up table entry (mode, 24-bit
  address) at $4801-$4803 + 4*index; writing $4806 starts it (instant here;
  $480C bit 7 = ready), skipping $4805/$4806 rows first when $480B bit 1;
  $4800 reads out tiles (8, 16 or 32 bytes for modes 0, 1, 2), decoding a row
  per tile row ($4807 rows per row when $480B bit 0); $4809/$480A count
  down. The decoder is bsnes's (byuu's rewrite after neviksti): binary
  arithmetic coding with 53 model states, contexts from the pixels left,
  above, above-left, a move-to-front colour list, then bitplanes.
- Data port ($4810-$481A): as bsnes (pointer $4811-$4813, offset $4814-$4815,
  step $4816-$4817, mode $4818: step/offset use, signedness, which of $4814 /
  $4815 / $481A adds the offset).
- Arithmetic ($4820-$482F): 16x16 multiply and 32/16 divide (quotient
  $4828-$482B, remainder $482C-$482D; by zero: 0 and the dividend), signed
  with $482E bit 0; instant.
- RTC-4513 ($4840-$4842; FEoEZ): snes/core/epson_rtc.* (its own class since
  the M24 follow-ups). Chip select, then command 3 (read) or $C (write), a
  start register, then nibbles with auto-increment; always ready. The 16
  registers keep their digits exactly as written (as bsnes: a game may
  write patterns and read them back; the first version converted to binary
  and clamped, which a read-back test would fail) and count in BCD by
  bsnes' rules (24-hour, and 12-hour with 12 -> 1 and AM/PM at 11 -> 12;
  months by their BCD index; leap years in BCD). Hold defers a second to
  its release; pause/stop stop counting. Seconds count emulated time; the
  core never reads the host clock: SnesConsole gives the host's local time
  at load (a new clock: that time, battery fine).
- The battery: a persistent 64-byte region "rtc" (the .rtc file): "NRTC",
  version 2, every register field, and the host time it was written (time
  given at load + emulated seconds since). Written after each game write
  (and while stopped); the frontend copies a saved one in after load and the
  chip applies it at its next use, counting on the time that went by while
  Nukora was closed (days, then seconds), as bsnes does.
- M24 follow-ups (the user's Tengai Makyou Zero): "SPC7110 CHECK PROGRAM ...
  RTC BACKUP NG, S-RAM BACKUP OK ... power cycle" on every launch, and no
  .srm. (1) SnesConsole's battery rule knew header kinds 2/5/6, not 9/A
  (coprocessor + RAM + battery + RTC: $F9): the RAM was not saved. Fixed,
  checked in snes_console_test. (2) The clock rewritten as above. (3) The
  real cause, found with the user's ROM and a trace of $4840-$4842: the
  commands were swapped. The game sends 3 then a register then data
  (writes), and $C to read. With them swapped the game's writes went
  nowhere and its reads saw nothing, the check program failed, and as
  nothing in the RAM or clock changed, no .srm/.rtc was written either.
- First start of FEoEZ (as on hardware with a new battery): "backup broken,
  press A" -> SPC7110 CHECK PROGRAM mode 1 (all OK) -> power cycle ->
  "backup broken, press B" -> mode 2 (RTC/S-RAM backup OK) -> power cycle ->
  the game; it then asks for the date and time. snes_power_cycle_check
  (snes/tests) plays this with the .srm/.rtc carried over between boots.
  Gap: the periodic IRQ outputs are not emulated.
- Tests: snes_spc7110_test. Not compared with real data yet: the cross-check
  against snes9x's spc7110dec (the 2008 decoder by byuu and neviksti,
  structured differently: a better oracle than bsnes's own code) is written
  but needs the user's OK to compile downloaded code.

## S-DD1 (M23: snes/core/sdd1.*)
- Maps: $00-$3F/$80-$BF:$8000+ the first 2 MiB, LoROM ($4805 bit 7 folds
  $20-$3F onto $00-$1F, $4807 bit 7 $A0-$BF); $C0-$FF four 1 MiB windows
  (C0-CF, D0-DF, E0-EF, F0-FF) through $4804-$4807 (low nibble; stored &
  $8F); battery RAM LoROM style ($70-$7D). Registers $4800/$4801 (channels:
  both bits set = decompress), $4804-$4807, readable.
- The S-DD1 sees the CPU's writes to $43x2-$43x6 (source address, byte
  count). A read at an enabled channel's source address (DMA in fixed-address
  mode; the CPU's own reads count too, as bsnes) starts the decompressor at
  the first and returns its bytes; after `count` bytes the channel's $4801
  bit clears. Other reads: ROM through the windows.
- Decompressor (as bsnes/snes9x, after Andreas Naive): input manager (the
  first byte's high nibble is the header: bitplane layout and context bits),
  eight Golomb bit generators (order n: code word "0" = 2^n MPS, "1"+n bits =
  a run of reversed-complement MPS then one LPS), probability estimator (32
  contexts, 33-state evolution table; the MPS flips on an LPS in states 0-1),
  context model (2/4/8 bitplanes or 8-bit pixels; 4 context-bit layouts),
  output as tile byte pairs or pixel bytes.
- Header: map mode $22/$32 scores as LoROM; a >4 MiB ROM whose LoROM header
  says S-DD1 is not taken for ExHiROM (Star Ocean: 6 MiB).
- Tests: snes_sdd1_test (maps and folds, registers, decompression through a
  real DMA, a second channel copies ROM, channel release, an all-zero stream,
  the first bits of an all-ones stream worked by hand, four header layouts
  split by a save state). Cross-checked (sandbox only, with the user's
  approval; not part of Nukora) against snes9x's sdd1emu.cpp, an independent
  implementation: 4000 random streams of four densities, all 16 headers,
  4.2 M bytes: identical. Star Ocean runs well (the user).

## SA-1 (M22: snes/core/sa1.*)
- A second W65816 (the same class as the 5A22's CPU) with its own Bus: the
  Sa1 class. 10.74 MHz: ROM, I-RAM, registers and internal cycles cost 2
  master clocks, BW-RAM 4. The waits when both CPUs want ROM or BW-RAM in the
  same cycle are not modelled (bsnes does); nor is the arithmetic unit's
  delay (results are there at once).
- Sync: behind the SNES CPU, caught up (run_until) when the SNES touches its
  registers ($2200-$23FF), I-RAM ($3000-$37FF), BW-RAM ($6000-$7FFF, $40-$4F)
  or the bank-0 vectors ($FFE0+, which SCNT can replace), and at every line's
  end. ROM reads need no sync. The IRQ to the SNES is updated at each sync,
  so it can be up to a line late when the SNES is not touching the cartridge.
- Maps. SNES: I-RAM $3000-$37FF, BW-RAM block (BMAPS) at $6000-$7FFF and
  linear at $40-$4F, ROM through the Super MMC ($00-$3F/$80-$BF:8000+ in four
  1 MiB windows C/D/E/F, each its own MiB unless its register's bit 7
  projects the register's choice there; $C0-$FF always by the registers).
  SA-1: I-RAM also at $0000-$07FF, BW-RAM block (BMAP; bit 7: the bitmap
  view) at $6000, $40-$4F linear, $60-$6F the bitmap (one pixel per address,
  4 bpp low nibble first or 2 bpp low bits first: BBF). Its vectors come from
  CRV/CNV/CIV ($00:FFFC/FFEA/FFEE); the SNES's NMI/IRQ from SNV/SIV when SCNT
  says so.
- CCNT: the SA-1 starts at CRV when RESB goes from 1 to 0 (held in reset at
  power-on), waits while RDYB, gets an IRQ (flag; line if CIE) or an NMI
  (edge, if CIE). SCNT raises the SNES's IRQ (with SIE). Messages both ways.
- Arithmetic as bsnes: signed 16x16 (32 bits), signed / unsigned division
  (remainder always positive), multiply-accumulate in 40 bits with overflow;
  MB cleared after each, MA too after a division; setting ACM clears MR.
- Variable-length bits: VDA+VBD as bsnes (fixed mode steps on VBD writes,
  auto mode on reads of $230D); reads 24 bits from ROM/I-RAM/BW-RAM.
- DMA: ROM/BW-RAM/I-RAM to I-RAM (starts on DDA's middle byte) or BW-RAM (on
  the high byte), not to itself; BW-RAM addresses as 18-bit offsets. Type 1
  character conversion: DDA's middle byte raises the SNES's character-DMA
  flag; the SNES's reads of BW-RAM then return converted tiles (each tile
  converted into I-RAM at DDA on its first byte) until CDMA bit 7. Type 2:
  every 8 pixels written to BRF become a tile row in I-RAM (bsnes' layout).
- Timer: H/V (1364 clocks a line, 262/312 lines) or linear (18 bits); IRQ on
  H, V (at H=0) or both; CTR resets it; HCR/VCR latched on reading $2302.
- Write protection: I-RAM's (SIWP/CIWP, per 256 bytes) applied; BW-RAM's
  (SBWE/CBWE/BWPA) not, as bsnes.
- Header: map mode $23 scores as LoROM; chipset $3x; BW-RAM size from $FFD8
  (the .srm).
- Speed: both CPUs busy with the SNES polling I-RAM: ~350 fps in the sandbox
  (-O2).
- Tests: snes_sa1_test (an SA-1 program in ROM: start from reset, I-RAM both
  sides, the three arithmetic modes, variable-length bits, bitmap 4/2 bpp and
  BMAP, BW-RAM windows, DMA, type 2 then type 1 conversion, IRQs both ways,
  the timer, I-RAM protection, the Super MMC incl. projection, vector
  replacement, save states). Not checked against real hardware: no SA-1 test
  ROMs or games in the sandbox; games are the real test.

## Super FX (M20: snes/core/gsu.*)
- Order changed from the plan (DSP-1 first): the Super FX needs no firmware
  and PeterLemon's CHIP/GSU tests exist, so it could be verified here.
- Core: 16 registers, SFR (Z CY S OV G R ALT1 ALT2 IL IH B IRQ), prefixes
  (ALT1-3, TO/WITH/FROM; MOVE/MOVES with B), every opcode of fullsnes' table.
  R15 is the address of the byte in the one-byte pipeline: pipe() returns the
  pipeline and loads the next byte; writing R15 (any instruction, the SNES)
  makes the next load come from R15 without advancing, so the byte after a
  jump/branch/LOOP (the delay slot) runs first. Branch target = address of
  the delay slot + offset; LINK #n = R15 (the next byte) + n. STOP: G off, the
  IRQ flag on (the line to the CPU unless CFGR bit 7), pipeline NOP, R15 at
  the byte after STOP. Branches do not end a prefix sequence (as bsnes).
- MERGE's Z flag is set when (R & $F0F0) != 0 (PeterLemon's hardware
  results; the "== 0" in some descriptions fails his test).
- Memory: GSU banks $00-$3F 32 KiB ROM (both halves), $40-$5F 64 KiB ROM,
  $70-$71 RAM (words: high byte at addr^1). Game pak RAM sized by header
  $FFBD (Cartridge; at least 32 KiB). The SNES side (Snes::gsu_read/write):
  $3000-$34FF registers and cache, $6000-$7FFF the RAM's first 8 KiB,
  $00-$3F:8000 LoROM, $40-$5F linear, $70-$71 RAM. With GO and RON the CPU's
  ROM reads give the vector pattern (00 01 00 01 04 01 00 01 00 01 08 01 00 01
  0C 01: vectors into WRAM $0100-$010C); with GO and RAN, RAM is open bus.
  The GSU waits (instruction boundary) for ROM/RAM the SNES has taken back.
- Cache: 512 bytes, 32 lines of 16, from CBR (CACHE: R15 & $FFF0, flushed
  when it changes; LJMP and PBR writes flush; the SNES stopping it resets CBR
  to 0); a line loads whole on a miss. The SNES's $3100+i is the cache's byte
  i; writing a line's last byte marks it valid (CACHEINJECT passes).
- Timing (bsnes' measurements, master clocks): cache hit 1 (21 MHz) / 2
  (10.7 MHz); ROM, RAM and a cache line's bytes 5 / 6; the ROM buffer ready
  5 / 6 after R14 changes (GETx/ROMB wait); FMULT/LMULT 3x or 7x the cycle
  (CFGR bit 5); MULT one cycle more unless fast. PLOT writes pixels straight
  to RAM; its pixel cache is modelled for time only (a flush of bpp bytes when
  a new 8-pixel group starts).
- Runs behind the CPU: Snes::sync_gsu() (run_until the CPU's clock, then the
  IRQ line) on GSU register/RAM accesses, on ROM reads while GO, and at every
  line end; Cpu::set_cart_irq() ORs the GSU's line with TIMEUP.
- PLOT layouts: 128/160/192 lines high (column-major tiles) and OBJ mode;
  2/4/8 bpp; transparency (POR 0), dither (POR 1), high nibble / freeze high
  (POR 2/3) for COLOR/GETC. RPIX reads back. Snes::gsu() for tests.
- Tests: snes_gsu_<name> x 31 (PeterLemon's instruction tests, PASS/FAIL
  read off the screen), snes_gsu_GSU<bpp>256x<h><demo> x 27 (CRC; pixel-
  identical to his screenshots except 256x192 PlotPixel, whose screenshot is 2
  lines higher than its own HDMA table puts it, while the 128- and 160-line
  versions, same code, match exactly), snes_gsu_test (delay slot, LOOP,
  LINK/JMP, ROM buffer + ROMB + GETBH/GETBS, cache timing and the $3100
  window, 10.7 vs 21 MHz, PLOT/RPIX/transparency/OBJ layout, LJMP into RAM,
  the IRQ line, the CPU's view while GO, stopping from outside, save states
  mid-run), snes_console_test (a Super FX cart loads with its RAM as .srm).
  ASan/UBSan clean.
- Not done: the GSU's exact pixel cache (RPIX after PLOT ordering is the
  same; only timing could differ), RAN/RON waits mid-instruction, the MARIO
  chip's / GSU-1's differences (VCR reads 4), Doom's and Yoshi's 128 KiB
  extended RAM quirks.

## Diagnostics (after M18)
- <data>/nukora.log (previous run: nukora.old.log; capped at 8 MiB):
  everything qInfo/qWarning, rcheevos at INFO (triggers, server calls), the
  state of every achievement when a game loads (active / unlocked /
  DISABLED), RetroAchievements' memory map for the game, "slow step" lines
  when an emulation step takes >= 100 ms (emulation / per-frame hooks /
  cheats+audio / picture hand-off), "interface thread blocked" when the GUI
  thread's 50 ms timer fires >= 300 ms late.
- Battery saves go to disk on Session::FileWriter's thread (newest data per
  file wins; waited for before a game changes, on close and exit, and in
  unthreaded runs). A write stalled by antivirus or a synced folder can no
  longer freeze the game. (A suspect for both the Zelda and ALttP freezes:
  both games write battery RAM on item/progress events.)

## Roadmap to 1.0 (agreed with the user, 2026-12-17)
- v0.5.0 SNES: the remaining chips SPC7110, CX4, OBC-1, ST010/ST011 (ST018,
  the ARM one, optional); S-RTC, Satellaview, Sufami Turbo and the rest only
  if someone asks. The distribution build (HANDOFF.md "For v0.5.0"). The
  speedrun groundwork (see "Speedrunning"): input recording and bit-exact
  replay, a determinism test per core (record, replay, compare the state), a
  frame-count timer. The user starts the website around then.
- v0.6.0 Game Boy and Game Boy Color (test suites: blargg, mooneye,
  SameSuite, dmg-acid2/cgb-acid2; boot ROMs optional).
- v0.7.0 the visual overhaul (the user's sketch, to be described), the Super
  Game Boy (needs the GB core and the SGB boot ROM), and the race mode's
  interface (built with the new UI, not twice).
- v0.8.0 Game Boy Advance (BIOS from the user or an open replacement).
- v0.9.0 polish, website, donation page.
- v1.0 the N64 (swapped with the GBA: by far the biggest core; its RDP likely
  needs GPU compute), extra polish, reported bugs.

## The name (after M27)
- The project was called Nemu (a working title) until v0.5.0; the user named it
  **Nukora**: luck, fortune and the sky (運, 福, 空), after the usual reading of
  "Nintendo" ("leave luck to heaven"). Every "Nemu" became "Nukora": the license
  header, the program (nukora-qt, nukora), the QML module (qrc:/qt/qml/Nukora),
  CMake options (NUKORA_*), nukora.log, the icons (frontend/qt/icons/nukora.*),
  the user agents. Kept working for what players already have:
  - the data folder: a default `...\Nemu` is moved to `...\Nukora` at the first
    start when the new one does not exist yet (frontend/paths.*
    adopt_legacy_data_dir; logged), so saves, states, library, settings and the
    RetroAchievements token carry over; NEMU_DATA_DIR still works;
  - state files: written with "NUKOSTAT", "NEMUSTAT" still read (common_test);
  - the test console's files: "NUKOTEST" (tests only).
  The SNES test ROM header title stays 21 characters ("NUKORA SYSTEM TEST").
  README.md was rewritten for players; the build and test-ROM details moved to
  CONTRIBUTING.md. Tests: paths_test (the move), common_test (old states).

## Speedrunning (the user's plan, said during M18)
Once Nukora gets donations, the user means to fund prize pools for speedrunning
contests run in Nukora's emulators. What that asks of Nukora (none built yet):
accuracy first (lag frames and load times as on hardware, which is why the
cores stay cycle-timed); a race mode that turns off what changes timing or
gives an edge (save states, rewind/fast-forward, cheats, mods, slow-down;
"no sprite limit" only changes the picture, so it could stay allowed);
input recordings that replay bit-exactly (deterministic cores: no host time
in the emulation, state from power-on, the ROM's hash and Nukora's version in
the file) so runs can be verified; frame counters/timing (emulated frames x
the console's exact rate) alongside real time. Keep cores deterministic and
replay-safe in every milestone.

### The groundwork (v0.5.0, built)
- **Input recordings** (`frontend/movie.*`, `Session::record_movie/play_movie/stop_movie`):
  a `.nkr` file holds the game's CRC-32 and size (after mods), the core options,
  the plugged devices, the cartridge clock's start, Nukora's version, the input of
  every frame (runs of identical frames stored once) with resets as flags, and a
  checksum of the whole save state every 600 frames (10 s). Recording and replay
  both restart the game from power-on: battery saves are not read or written
  (the player's own saves stay untouched), and the cartridge clock (SPC7110's
  RTC-4513) starts at `kMovieClock`, 2000-01-01 12:00:00, through
  `Console::set_clock_time`. Save states and cheats are refused while one runs;
  a reset during a recording is recorded; fast-forward and pause are fine
  (frames are frames). A replay compares each checkpoint, names the first
  10-second stretch that drifted, and gives a verdict at the end; achievements
  are not run during a replay. The input reaches the console through
  `EmulationThread::set_frame_input`, a hook called before every frame, so
  recording works at any fast-forward step size.
- **The run's timer**: `Session::frames_run()` / `run_time()`, emulated frames
  since the load (or the recording/replay) x the console's frame rate, so lag
  frames count as on hardware. The app shows it top right (View > Show the
  timer; always while recording); the SDL program in its title.
- **Determinism, per core**: `determinism_test` runs each game three times with
  the same pseudo-random input (two straight, one from a half-way state) and
  compares state checksums every second. What it found: padding bytes inside
  structs saved whole (`Archive::io` on a struct) are whatever memory held, so
  two runs gave different states. Every such struct now has explicit zeroed
  `pad` fields (same sizes: old states still load); `tools/check_state_padding.py`
  (a ctest where clang++ exists) finds any new gap from the compiler's layout.
  (`std::has_unique_object_representations` cannot check it: it rejects every
  struct holding a bool.)
- Across machines (the user's MMX2 run, recorded on Windows/MSVC, replayed on
  Linux/GCC): the game ran identically, but every checkpoint differed by the same
  CRC delta. A Windows save state showed why: the 3 padding bytes after
  `Dsp::Voice::env_mode` (a u8 enum before an int). `voices_[i] = Voice{}` copies
  a stack temporary: GCC zeroes it whole, MSVC leaves stack leftovers (0x7F) in
  the padding. Setting those 8 bytes to 0x7F in the Linux state gave the Windows
  checksum exactly. The gap finder had skipped enum-typed fields; it now sizes
  enums and fails on any field it cannot size in a struct saved whole.
  `determinism_test` also fills every heap allocation with a changing byte (heap
  leftovers), but stack temporaries like this one only the gap finder catches.
  Recordings made before this fix on MSVC carry the old checksums.
- Achievements during a recording (found by the user in MMX2): a recording
  starts from power-on, which builds a new SNES behind the same Console object,
  and the achievements kept reading the old one's freed memory: false unlocks,
  and likely the 40 fps drop then. `Achievements::doFrame` now compares the
  console's memory regions every frame and follows them.
- Not yet: race mode (v0.7.0, with its UI), the ROM-hash/version checks a
  contest would want beyond the CRC, a recording's own name/author UI.

## SNES: the picture and the frontend (M18: snes/core/ppu_render.cpp, snes_console.*)
- Scanline renderer with catch-up. Ppu::catch_up() draws the current line up
  to the beam before every PPU register write (Ppu::write calls it first) and
  before STAT77 reads; Snes::line_end() -> Ppu::end_line(v) finishes line v
  (the CPU calls it before V advances). Beam x = (H - 72) / 4 clamped to
  0..256: dots 18-273 are pixels 0-255, so HDMA (H 1104) lands after the line.
  A real H-IRQ write mid-line lands at x 174 (snes_ppu_test).
- Visible lines 1-224 (1-239 with overscan), latched with interlace at the
  frame's start. BG row = line + VOFS (the PPU's one-line offset: games set
  VOFS -1); sprite row = line - 1 - Y; Mode 7 y = line.
- Layers draw per range into per-line buffers (15-bit colour + depth); depth
  tables per mode (kDepth) put sprites between BG priorities; BG3's bit-3
  variant of Mode 1 has its own table. compose() picks main and sub screens
  per pixel (TM/TS, TMW/TSW with the 6 window areas), then colour math
  (CGWSEL clip/prevent regions, CGADSUB per layer, OBJ palettes 4-7 only;
  half not where clipped nor against an empty sub screen, which uses the
  fixed colour), brightness by table. Output is 512 wide internally; a frame
  without hires lines is compacted to 256. Hires: even pixels = sub screen
  (its backdrop CGRAM 0), odd = main.
- Sprites per line at its start (as evaluated on the line before): 32 in range
  from the first (OAMADD priority rotation: (oam_addr >> 2) & 127), the 33rd
  sets range over; slivers fetched last-listed first, the 35th sets time over
  (so the first sprites drop out); drawn in fetch order (later wins: OAM order
  beats priority). X 257-511 not wrapping: out of range; X 256 quirk kept.
  Rectangular sizes flip by square halves. OBJ interlace halves the height.
- Mosaic: one counter from line 1 (Mode 7's vertical uses BG1's bit).
  Offset-per-tile (modes 2/4/6): column 0 never; BG3's map row VOFS3 (H) and
  +8 (V); Mode 4 one entry with bit 15 choosing; bit 13 BG1, 14 BG2.
- Mode 7: bsnes' formula (products masked to 64ths, 13-bit scroll/centre,
  10-bit clip), repeat modes 0-3, flips, EXTBG with bit 7 as priority, direct
  colour.
- Speed: ~300 frames/s for a busy Mode 1 scene with 128 sprites, the whole
  system included (Release, this sandbox). ASan/UBSan clean.
- Not modelled (M19 candidates): the PPU's fetch pipeline within a line (a
  write takes effect at the beam, not a few dots later), VRAM/CGRAM/OAM writes
  during active display going to the PPU's current address, the "early read"
  INIDISP/SETINI glitches, OBJ interlace details, hires colour-math corner
  cases.
- Console adapter (SnesConsole): system "snes" (.sfc/.smc; registry by
  extension, 512-byte copier header skipped for hashes); 8:7 pixels, display
  256 x 224/239 whatever the frame's size; frame rate 21477272.7 / 357366
  (NTSC; the short line every other frame) or 21281370 / 425568 (PAL); audio
  through common/stereo_resampler.h (windowed sinc, 2x16 taps, 256 phases,
  cutoff 0.45 x the lower rate) 32040 -> 48000 with the session's rate scale;
  pad inputs in JOY1 bit order (B Y Select Start Up Down Left Right A X L R;
  L/R also take L2/R2), opposite directions cancel; states "SNES" v1 + CRC-32
  of the ROM; regions "wram" (mapped $7E0000) and "sram" (persistent .srm
  when the header's chipset says battery: 2, 5, 6); read patches with the
  $80-bank mirror; option "region" (auto/NTSC/PAL, next load). Cartridges
  needing a coprocessor are refused with the chip's name (M20+).
- Frontend: RetroAchievements console 3 with its address map (WRAM at 0,
  cartridge RAM at $020000; Achievements::doFrame), libretro DAT/thumbnails
  "Nintendo - Super Nintendo Entertainment System", cheats: Pro Action Replay
  (AAAAAAVV; RAM write in WRAM, else a read patch) and raw 24-bit; the SNES
  Game Genie "XXXX-XXXX" (after M18: Mesen2's decoder, read from its source,
  and bsnes' bit table agree on every one of 10000 random codes).
- Tests needing ROMs: peterlemon/ppu/ holds PeterLemon's PPU demos (his SNES
  repository, folder PPU) and Games/MonsterFarmJump; not redistributed.
- undisbeliever's snes-test-roms: built with bass-untech (its git submodule,
  cloned with the user's go-ahead). All 71 non-glitch ROMs run and were looked
  at against their descriptions; 21 are ctest checks (snes_ud_*, folder
  undisbeliever/): object-dropout (32 sprites, 34 slivers, X=256 counting
  towards both), vram-mid-scanline (white: writes outside vblank ignored),
  window logic, HDMA to CGRAM, and all 15 vmain-* ROMs, which must and do draw
  identical pictures with and without VMAIN remapping. The hardware-glitch-
  tests (INIDISP/SETINI early read, DMA/HDMA chip-revision crashes) are not
  emulated and not run.

## SNES: the 65C816 (M14, snes/core/w65816.*)
- One class, `W65816`, for the 5A22's CPU now and the SA-1 later. It talks to
  a `W65816::Bus` (virtual read/write/idle; ~300 M cycles/s in a release
  build, ~110x what the SNES needs). Each call is one cycle: read/write for
  cycles with VDA or VPA, idle() for internal ones; read() says which kind
  (Opcode = VDA+VPA, Program = VPA, Data = VDA, Vector = VDA+VPB). The 5A22
  bus (M15) will charge accesses 6/8/12 master clocks by address and idle
  cycles 6.
- Verified against Tom Harte's SingleStepTests (github.com/SingleStepTests/
  65816, MIT; 2.6 GB of JSON, not in the repository: clone it into
  snes/tests/data/65816 or point NUKORA_65816_TESTS_DIR at its v1/ folder).
  w65816_test compares registers, memory and every cycle: for bus cycles the
  address, value, read/write and kind; internal cycles must be idle (their
  address is not compared: the SNES does not see them). 12 s for all 5.08 M
  tests. M15: 264 tests are skipped, (d,x) in emulation mode with DL != 0
  and the pointer at $xxFF: the suite reads the pointer's high byte from the
  next page; hardware stays in the page (gilyon's cputest, verified on
  hardware, checks it as test $27; with the suite's behaviour it fails).
  Passed 100% after three fixes (WAI state leaking between tests in
  the runner; WDM's 2nd cycle is internal; the (a,x) pointer reads of JMP/JSR
  are data, not program, reads).
- Conventions the tests settled: emulation mode keeps P's bits 4-5 set
  (PLP/RTI/REP: |0x30) and S in page 1 (initial states may have another high
  byte: normalize()); PHP/BRK push P as is (bit 4 = B = 1), IRQ/NMI push
  it with bit 4 clear; emulation-mode read-modify-write's extra cycle is a
  write without VDA (internal: idle here, no bus write on the SNES); the
  65816's own stack instructions (PEA, PEI, PER, PHD, PLD, PLB, JSL, RTL,
  JSR (a,x)) use all of S and then put it back in page 1; the 6502's
  instructions wrap direct page within the page in emulation mode only when
  DL = 0, and [d]/PEI never do; one MVN/MVP test is the whole move (the CPU
  does one byte per step and re-executes, 7 cycles a byte).
- Interrupts: every cycle samples NMI-pending/IRQ-and-not-I; an interrupt is
  taken after an instruction when it was pending at that instruction's last
  cycle (so CLI delays one instruction). NMI is a latched edge (nmi()), IRQ a
  level (set_irq()). WAI ends on either line, even IRQ with I set (then no
  interrupt, execution continues). STP until reset(). Hardware interrupts:
  a dummy opcode read + an internal cycle, then pushes (PBR in native mode),
  vectors read as Vector cycles in bank 0, PBR = 0, D cleared. The exact
  5A22 timing of NMI/IRQ against the PPU is M15's job.

## SNES: the 5A22 system (M15: snes/core/cpu.*, ppu.*, cartridge.*, snes.*)
- `Snes` joins Cartridge, Ppu, Cpu (the 5A22) and 128 KiB WRAM; `read_a`/
  `write_a` is the A bus (24-bit), `read_b`/`write_b` the B bus ($21xx).
  `run_frame()` runs until V wraps to 0. No Console adapter yet (M18).
- Cartridge: header scored at $7FB0/$FFB0/$40FFB0 (bsnes' weights: the
  reset vector's first opcode, checksum pair, map mode); copier header
  dropped (size % 1024 == 512); LoROM (ROM also in $40-$6F lower halves,
  SRAM $70-$7D:0000-7FFF), HiROM (SRAM $20-$3F/$A0-$BF:6000-7FFF), ExHiROM;
  non-power-of-two ROMs mirrored like the boards; region from the country
  code (2-12 PAL); FastROM bit; chipset byte kept (coprocessors: M20+).
- Cpu (5A22) is the W65816's Bus. Access speed per bsnes' formula (ROM 8,
  6 in $80+ banks with MEMSEL; $4000-$41FF 12; $2000-$3FFF/$4200-$5FFF 6;
  internal 6). Reads see the bus 4 clocks before the end of their cycle,
  writes land at its end. Time in master clocks; events within a line are
  handled when step() passes them (next_event_h()), so a cycle is a few
  additions: NMI flag at H=2 of line vdisp (225/240; cleared at line 0),
  V IRQ at H=10 of VTIME, H IRQ at HTIME*4+10 (edge, once), HDMA init at
  V=0 H=12, HDMA at H=1104 of visible lines, DRAM refresh at H=538 (40
  clocks), auto-joypad from H=130 of line vdisp (33 steps of 128 clocks;
  busy 4224), line 1364 (1360 NTSC non-interlace odd field line 240; 1368
  PAL interlace odd field line 311), 262/312 lines (+1 interlace even field).
  Measured: NMI handler at V=225 H=88, V IRQ at H=92, H IRQ(200) at H=886
  (event + the instruction in progress + ~62 clocks of interrupt sequence).
- DMA/HDMA: flagged transfers start after the next CPU cycle, on the 8-clock
  grid; DMA 8 + 8/channel + 8/byte; HDMA 18 overhead (anomie; unverified) +
  8 per active channel per line (its table read) + 8/byte (+16 indirect
  reload; an ending indirect channel reads one byte, none if no later channel
  is active); HDMA preempts DMA between bytes and cancels DMA on its channel;
  the CPU resyncs to its cycle length after. A bus cannot reach $2100-$21FF,
  $4000-$41FF, $4200-$421F, $4300-$437F; WRAM<->$2180 does nothing.
  HDMAEN set mid-frame runs uninitialised channels (as hardware: games set
  it in vblank; the first test did not and wrote garbage).
- Multiply/divide: bsnes' per-cycle algorithm (8 / 16 steps, readable
  part-way; a write while busy is ignored). Joypads: 16-bit shift registers,
  1s after 16 reads; auto-read clears JOYn then shifts a bit per 256 clocks.
- PPU (registers only; rendering M18): VRAM/CGRAM/OAM ports with VMAIN
  remapping and increments, the VRAM read prefetch (refilled from the
  address BEFORE it increments: a block read needs one dummy read; nesdev
  wiki; bsnes and Mesen agree), VRAM writes lost outside vblank/forced blank,
  OAM low-table word latch, CGRAM byte latch, BGnHOFS/VOFS and Mode 7 shared
  latches, M7 multiplier ($2134-6), counter latch ($2137 or WRIO bit 7
  falling), OPHCT/OPVCT flip-flops, STAT77/78 (versions 1/3, PAL bit), PPU1/
  PPU2 open bus. All writes kept in regs_ for the renderer.
- APU: four ports that echo what the CPU writes (initially $AA $BB), enough
  for the boot ROM upload loop; M16 replaces them.
- Test ROMs (snes/tests/roms/, not in the zip): cputest/cputest-{basic,
  full}.sfc (gilyon, MIT; built from source with cc65: `make` in
  snes-tests/cputest) and peterlemon/CPU*.sfc (PeterLemon/SNES CPUTest/CPU).
  snes_text_runner reads the BG tilemap as ASCII from VRAM (both suites print
  that way), presses A when asked, --run-all judges the last screen.
- Speed: ~1270 frames/s headless for CPU + timing (21x real time).

## SNES: the SPC700 and the S-SMP (M16: snes/core/spc700.*, apu.*)
- Spc700: one Bus call per cycle (read/write/idle), dummy reads at their real
  addresses (the byte after the opcode; destinations read before written;
  TSET1/TCLR1 read twice) because S-SMP reads can have effects (counters
  clear). SingleStepTests' spc700 (MIT, 81 MB, snes/tests/data/spc700 or
  NUKORA_SPC700_TESTS_DIR): 256,000/256,000 on the first run, every cycle's
  kind/address/value. DIV's overflow behaviour and DAA/DAS as bsnes.
  SLEEP/STOP halt (two cycles per step, as the suite lists).
- Apu: 64 KiB RAM (writes to $F0-$FF land in RAM too, if TEST bit 1), the
  64-byte boot ROM at $FFC0 (CONTROL bit 7; verified by uploading through
  the real protocol in snes_apu_test and by spctest), $F0-$FF: TEST (only
  with P clear; wait states {24,48,120,240} crystal clocks per cycle,
  external for RAM, internal for I/O/ROM/idle; the timers slow less:
  {1,2,4,8}), CONTROL (timer enables: 0->1 resets the counts; bits 4/5 clear
  the input ports 0-1/2-3), DSPADDR/DSPDATA (M16: a register array; M17
  the DSP), ports, $F8-$F9, timer targets (0 = 256), counters (4-bit,
  cleared by reading). Timers: stage 1 toggles every 64 (T0/T1) or 8 (T2)
  cycle ticks, stage 2 counts its falling edges gated by TEST (bit 3 on,
  bit 0 off): 8 kHz and 64 kHz.
- Clock: 24.60672 MHz (32040 Hz x 768, bsnes' measured figure; nominal
  24.576), 24 crystal clocks per cycle. Ticks: master clocks x
  ticks_per_master == APU clocks x ticks_per_apu (NTSC master exactly
  236250000/11 Hz, PAL 21281370 Hz; reduced by their gcd), rebased when
  large. 10 frames: CPU 0.166392 s, APU 0.166393 s.
- The two CPUs: the APU runs behind and catch_up(cpu_clock) runs it to the
  CPU's time when the CPU reads a port and at every line end (Cpu::end_of_line
  -> Snes::line_end). CPU port writes are queued with their tick time; the
  APU sees one once it reads at or after that time, so it may lag freely.
  APU port writes are queued likewise and a CPU read at time T sees those
  up to T. Remaining approximation: whole SPC700 instructions, so a CPU write
  landing inside the instruction that overshoots a catch-up is seen at the
  APU's next read of the port (documented in apu.h).
- spctest needs spcasm: cargo's spcasm 2.0.0 needs nightly; built here with
  RUSTC_BOOTSTRAP=1, RUSTFLAGS="--cap-lints warn", rust-toolchain.toml
  removed and three `?` in src/common.rs given `.map_err(|e| *e)`.
- Speed: CPU + APU ~840 frames/s headless (14x real time).

## SNES: the S-DSP (M17: snes/core/dsp.*)
- One step() per SPC700 cycle time (24 crystal clocks, Apu::tick), 32 steps a
  sample: 32040 Hz. Each step runs the stages the chip runs then: voices
  staggered through V1-V9 (V1 directory address / SRCN, V2 directory entry,
  ADSR1, pitch low, V3 pitch high / BRR header and byte / pitch modulation,
  key-on start-up, interpolation, noise, envelope, V4 BRR decode and pitch
  step and left output, V5 right output and ENDX, V6-V9 the OUTX/ENVX/ENDX
  write-backs), echo in steps 22-30, the per-sample globals in 27-30. The
  schedule and stage contents follow blargg's research (SPC_DSP notes,
  spc_dsp6); the code is Nukora's own (not snes_spc's, which is LGPL).
- Gaussian table: the DSP ROM's 512 entries, diffed against Mesen2's copy
  (identical). Rate counter: 30720-step down-counter with the 32 periods and
  offsets; envelope, noise share it.
- Register writes: ENVX/OUTX writes set the stage buffers (the voice's next
  write-back stores what was written), KON goes to new_kon (taken every
  other sample, cleared 63 clocks after), any ENDX write clears it.
- Bug found by spc_dsp6 ("Misc/noise rates" hung): the noise LFSR advanced
  when the rate counter did NOT fire. blargg's ROMs print "PASSED TESTS" at
  the end and "Failed nn" (+ data) on a failure: checked by breaking ENDX on
  purpose (caught: "Failed 02"). The runner's --fail must be "Failed".
- spc_dsp6 takes 8852 frames (~14 s in Release); spc_smp 2176 frames
  (exhaustive tests); the runner reads the console in scroll order and can
  print a transcript (--transcript) of every line shown.
- Output: Dsp::output() collects left/right pairs; Snes::run_frame() clears it
  first, so Snes::audio() is that frame's sound (~533 pairs at 60 Hz);
  Snes::sample_rate() 32040. The Console adapter resamples it (M18).
- .spc: Apu::load_spc (RAM, the 64 bytes under the boot ROM, DSP registers,
  SPC700 registers, $F1/$F2/$FA-$FF/$F4-$F7 from RAM, echo area cleared).
  snes_spc_play file.spc|rom.sfc [seconds] [out.wav]. PeterLemon's SPC700
  demos (SNES/SPC700/*.spc and their ROMs) play; low peaks in FFVIIPrelude
  are its own volumes (voices 25/127, master 63).
- A bit-exact comparison against blargg's snes_spc (from game-music-emu)
  was blocked by the sandbox's safety check; not attempted another way.
- Speed: CPU + APU + DSP ~620 frames/s headless (~10x real time).
- The user heard "popping" in the WAVs. Measured (every sample step against
  the DSP's register writes): the pitch-modulation demo re-keys a voice at
  full volume at 1.72 s (KON drops its envelope to 0 at once: as on hardware);
  Axel F's sharp steps around 14 s are its sawtooth lead, no register write
  near them; and both files ended mid-wave. snes_spc_play now fades the last
  20 ms. BRR decode re-checked against the reference description.
