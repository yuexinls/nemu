# Nemu: working notes (paste this at the start of every session)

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
| 11. Qt 6 Quick shell, playable | done in the sandbox (Qt 6.4, offscreen + software renderer): App split into Session + SDL loop, window-free SDL audio/gamepads, `nemu-qt` (menus, scene-graph picture, drag and drop, toasts); **not yet run on Windows with Qt 6.12** |
| 11 (follow-up) | user-verified on Windows (Qt 6.12, 180 Hz screen): smooth with display sync |
| 12. Library manager | done in the sandbox: central data folder (%APPDATA%\Nemu) with import of old saves, game library (SQLite via Qt SQL, games by SHA-1 without dump header, background scan), list page with snapshots, play time, last played, search, sort, favorites, hidden games, settings remembered; **not yet run on Windows** |
| 13. Polish | done in the sandbox: PNG screenshots, settings window (remapping, volume, video), box art + names from libretro, cheats (Game Genie, RAM codes) + mods (IPS/BPS per game), RetroAchievements softcore (rcheevos v12.5.0); **not yet run on Windows** |
| SNES core | after the v2 interface has settled (may run alongside M11-M13) |
| Later polish: debugger views, config file, PNG screenshots | not started |

The user's target architecture (Whiteboard "Nemu architecture and roadmap"):
Qt 6 Quick/QML shell -> library manager + integrations -> emulation host
(own thread) -> common emulator interface -> cores (NES, test console, SNES,
N64). Decisions agreed in the M9->M10 discussion: cores stay headless (no SDL in
a core); the game is drawn inside Qt Quick (scene-graph texture), SDL kept only
for gamepads and audio; no separate SDL window next to Qt; games identified by
hash; metadata owned by the library; IPS/BPS applied at load.

M5's exit criterion ("SMB / Donkey Kong playable") cannot be checked without
commercial ROMs; it needs a homebrew/demo ROM run on the user's machine.

## Tests (167 in ctest with all ROM folders present; 22 without any test ROMs; +1 `sdl_io_test` with either frontend, +3 `qt_shell_test`, `library_test`, `achievements_test` with the Qt shell: 171 with everything)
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
  528 527 528. Nemu matches both row for row.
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
  for a program that pumps it) form the library `nemu_sdl_io`, shared by both
  programs. SdlGamepads tells SDL not to install signal handlers when there is
  no SDL video (else Ctrl+C would become an unread SDL_QUIT). `SdlPlatform` +
  `main.cpp` are the SDL program (`nemu`, `-DNEMU_BUILD_FRONTEND=ON`).
- `frontend/qt/` (M11, `-DNEMU_BUILD_QT=ON`, program `nemu-qt`): a static QML
  module "Nemu" (library `nemu_qt_ui`, imported with Q_IMPORT_QML_PLUGIN) with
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
  Windows: windeployqt runs after each build of nemu_qt; the test is built into
  its own folder (frontend/qt/tests/<config>) and gets Qt's bin folder on PATH via
  ENVIRONMENT_MODIFICATION. (In nemu-qt's folder it picked up windeployqt's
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
- Build time (user: 10-20 min on Windows): the VS generator built one project at
  a time and one file at a time; ~450 files (SDL's ~300 from source). Now /MP
  (top-level add_compile_options, before SDL and rcheevos are added, so they
  get it too) and `--parallel` in the instructions; NEMU_BUILD_TESTS=OFF skips
  every test program. A tests-off build of both programs takes 45 s on the
  sandbox's 2 cores (installed SDL). Rebuilding no longer needs a fresh build/.
- Controls drawing (replacing Nemu's own): the user's "Nes Controller SVG
  Vector" by Alex Martynov (SVG Repo, CC BY; credited in Help > Credits as the
  licence asks: author, licence link, changes = recoloured). Kept as-is in
  frontend/qt/art/nes-controller.svg; ControllerMap.qml draws its 14 paths
  with QtQuick.Shapes (PathSvg, odd-even fill, theme colour), the numbers
  pre-scaled by 420/113 (all commands absolute) so curves stay smooth (a
  scaled Shape tessellates coarsely; CurveRenderer is 6.6+). Box positions come
  from the SVG's coordinates. Leader lines stay above the drawing (below, they
  vanished inside the outline with the software renderer).
- M13 follow-up (user's visual requests):
  - Settings say less: short labels, explanations moved to tooltips; Controls
    is ControllerMap.qml, an original neutral drawing of a classic pad (not
    Nintendo's design) with each button's binding in a box joined to it
    (Keyboard/Gamepad tabs, × clears, "All buttons" shows the full list);
    pad buttons get short names (pad_button_short). Property names in a
    Control must not collide with Control's own (left/right/... are FINAL).
  - Icon: frontend/qt/icons/nemu.png (window icon, a QML module resource) and
    nemu.ico (the .exe, via nemu.rc on Windows), both made by
    tools/make_icon.py from any square PNG; the current one is a stand-in "N".
  - Unlock card (AchievementCard.qml): badge, title, description, points, top
    right for 5 s, queued; Achievements::unlocked(...) replaces the toast.
    QML's images go through CachingNetworkFactory (network_cache.h): a disk
    cache in <data>/cache/network, PreferCache, so badges load once.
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
    FetchContent (or NEMU_RCHEEVOS_DIR), built as a C library from src/*.c,
    rapi, rcheevos, rhash (not rc_libretro.c), RC_CLIENT_SUPPORTS_HASH.
    Softcore only (hardcore off: the server downgrades unknown clients, and
    approval needs 6+ months public, a privacy policy, a unique user agent
    "Nemu/x.y.z (OS ver) nes/x.y.z" + rcheevos' clause). Memory: the core's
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
  dialogs), pad buttons via padEvent(); Nemu's own keys are refused by a list
  (with the modal settings dialog open, window Shortcuts do not fire, so they
  would otherwise be bound and then lost to the shortcut). Session volume
  scales samples (0-100). SystemInfo::pixel_aspect (NES 8/7) drives the view's
  TV shape (whole pixels vertically, 8/7 as wide). EmulatorView's property is
  `smoothPixels` (QQuickItem already has `smooth`).
- Data folder (M12): `default_data_dir()` (frontend/paths.*): NEMU_DATA_DIR, else
  %APPDATA%\Nemu / ~/Library/Application Support/Nemu / $XDG_DATA_HOME or
  ~/.local/share/Nemu (= Qt's AppDataLocation with no organization name; the Qt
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
  `state_file.*`: "NEMUSTAT" header (format 1, system id, unix time, RGB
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
  Nemu ...` notice (CMakeLists.txt, Makefile, .py: same text with `#`). New files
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
    #   cmake -B build -DNEMU_BUILD_QT=ON -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64"
    #   cmake --build build --config Release --parallel ;  build\frontend\qt\Release\nemu-qt.exe
    #   (--parallel: projects at once; /MP: files at once (MSVC + VS generator). NEMU_BUILD_TESTS=OFF: no tests.)
    #   (building only --target nemu_qt leaves qt_shell_test unbuilt: ctest says "Not Run")
    # Windows / any generator (primary). To also build the SDL program:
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
