# Building and testing Nukora

Nukora is written in C++20 and built with CMake. The emulation cores and their
tests need nothing else; the application needs Qt 6 (and SDL2 for sound and
gamepads). How each part of the emulation works, and why, is in
[NOTES.md](NOTES.md). (this file was completely written by Claude)

Every source file starts with the MPL 2.0 header (see any `.cpp` file for that).

## The application (Qt)

Needs Qt 6.4 or anything newer, with the Qt SVG module, and SDL2.

```
cmake -B build -DNUKORA_BUILD_QT=ON -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
build\frontend\qt\Release\nukora-qt.exe [path\to\game]
```

- **Updating the sources:** after extracting a new version over an old tree,
  delete `build/` first. (The CMake options were renamed from `NEMU_*` to
  `NUKORA_*` with the project's name, so a build folder from before the rename
  must be made again.)
- **Then configure, then build.** With `--parallel`, a build that has to re-run
  CMake itself may run it in several projects at once, which can fail with
  "MSB8066 Custom build for ...CMakeLists.txt"; building again gets past it.
- **Qt SVG** draws the controllers on the Controls page. If CMake reports
  `Qt6Svg` missing, add "Qt SVG" for the kit in the Qt Maintenance Tool.
- **Build speed.** `--parallel` builds several projects at once, and each
  compiles its files in parallel (/MP). A rebuild only recompiles what changed.
  `-DNUKORA_BUILD_TESTS=OFF` skips the test programs for a build that is only
  for playing. The first build compiles SDL from source (~300 files); with SDL
  installed (vcpkg), CMake uses it instead. `--target nukora_qt` builds only
  the program (ctest then reports its tests as "Not Run").
- **On Windows** the build copies Qt's DLLs, plugins and QML modules beside
  `nukora-qt.exe` (windeployqt), so it starts from Explorer.
- **Command-line options:** `--fullscreen`, `--stretch`, `--mute`,
  `--set ID=N` (a core option), `--no-pace`, `--data-dir DIR`, `--help`.
  A `portable.txt` beside the program keeps the data in a `data` folder there.
- **Your own application icon:** `python tools/make_icon.py your_icon.png` (a
  square PNG, 256x256 or more), then rebuild. The icons live in
  `frontend/qt/icons/` (`nukora.png`, `nukora.ico`).

## Making a release

The version is written once inside of `common/version.h` (`NUKORA_VERSION` and
`NUKORA_STAGE`); CMake, the program's file details, the package name and the
release workflow all read it from there.

To build the release zip yourself:

```
cmake --build build --config Release --parallel
cmake --install build --config Release --prefix out     (a folder to try: out\nukora-qt.exe)
cd build && cpack -C Release                            (Nukora-<version>-windows-x64.zip)
```

The package holds `nukora-qt.exe`, Qt beside it (windeployqt, run on the
installed copy), the MSVC runtime DLLs, `README.md`, `LICENSE.txt`,
`THIRD-PARTY-NOTICES.md`, the bundled software's licences in `licenses/`, and
`docs/release-notes/v<version>.md` as `RELEASE-NOTES.md`.

On GitHub, `.github/workflows/release.yml` does the same when a tag is pushed:

1. Set the version in `common/version.h` and write
   `docs/release-notes/v<version>.md`.
2. `git tag v0.5.0-alpha` and `git push origin v0.5.0-alpha` (the tag must match
   the version, or the workflow stops).
3. The workflow builds with Qt 6.12.1, runs the tests, packages the zip and
   opens a draft release with it. Check it then press *Publish*.

"Run workflow" on the Actions tab builds the zip without a release, to try it.
Releases are unsigned for now.

## The tests

```
cmake -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Test ROMs, test data and chip firmware are not included (you need to get them yourself). Each test whose files are missing is simply left out, so the suite always runs. Everything below is optional.

### NES

Put the `.nes` files, flat, in:

| Folder (in `nes/tests/roms/`) | What |
|---|---|
| `blargg/` | blargg's CPU suite |
| `blargg2/` | blargg's PPU suite |
| `blargg3/` | `mmc3_test` |
| `holymapperel/` | Holy Mapperel's `testroms` |
| `blargg4/<suite name>/` | The accuracy-pass suites: one folder per nes-test-roms suite, with any `rom_singles` moved up into it |

### SNES

The CPU (65C816) and the sound CPU (SPC700) are checked against Tom Harte's
SingleStepTests (2.6 GB and 81 MB of JSON):

```
git clone --depth 1 https://github.com/SingleStepTests/65816 snes/tests/data/65816
git clone --depth 1 https://github.com/SingleStepTests/spc700 snes/tests/data/spc700
cmake -B build
```

(Or point `-DNUKORA_65816_TESTS_DIR=` / `-DNUKORA_SPC700_TESTS_DIR=` at another
copy's `v1` folder.)

Test ROMs go in `snes/tests/roms/`:

| Folder | What |
|---|---|
| `cputest/` | gilyon's `cputest-basic.sfc` and `cputest-full.sfc` (github.com/gilyon/snes-tests, releases) |
| `spctest/` | gilyon's `spctest.sfc` |
| `peterlemon/` | PeterLemon's `CPU*.sfc` and `SPC700*.sfc` (CPUTest/CPU and CPUTest/SPC700 in github.com/PeterLemon/SNES), flat |
| `peterlemon/ppu/` | PeterLemon's PPU demos (the `.sfc` files from PPU/, and Games/MonsterFarmJump): their pictures are checked by CRC |
| `peterlemon/gsu/` | PeterLemon's Super FX tests (CHIP/GSU: the `GSUTest` ROMs and the 2/4/8BPP demos) |
| `blargg/` | blargg's APU tests: `spc_smp.sfc`, `spc_timer.sfc`, `spc_mem_access_times.sfc`, `spc_dsp6.sfc` |
| `undisbeliever/` | undisbeliever's snes-test-roms (build them with their `make`, which needs the bass-untech submodule), the `.sfc` files from `bin/`, flat; the ones CMakeLists.txt names are checked |
| `games/` | Your own games, for the checks that play them through (CMakeLists.txt names them: Tengai Makyou Zero, Mega Man X2) |

Chip firmware goes in `snes/tests/firmware/` (`dsp1b.rom`, `cx4.rom`,
`st010.rom`, `st011.rom`); with it, the chip tests run the real programs.

### Determinism

Input recordings rest on every core running the same way twice.
`determinism_test` runs a few games (whichever of nestest, the SNES games and
demos above are present, plus the built-in test console) three times with the
same input and compares the whole state every second; `movie_test` records and
replays through the session. A struct saved whole into a state must have no
padding (see `common/archive.h`): `tools/check_state_padding.py` checks this
from the compiler's layouts and runs as a test where clang++ is installed.

### Tools

- `snes_spc_play music.spc [seconds] [out.wav]` (an `.spc` file, or a ROM,
  which runs the whole console) writes a 32040 Hz stereo WAV.
- `snes_frame_check game.sfc --frames N --png out.png` saves the picture after
  N frames (`--press`, `--hold` for buttons).
- `snes_power_cycle_check game.sfc --boot FRAMES[:BUTTONS@FROM-TO] ...` plays a
  game through power cycles, keeping its battery files between them
  (`--firmware`, `--crc`, `--png`).

## The SDL program

A small, single-window player without the library, mostly for testing (the
same consoles as the application):

```
cmake -B build -DNUKORA_BUILD_FRONTEND=ON
cmake --build build --config Release --parallel --target nukora
build\Release\nukora.exe path\to\game        (or drop a game file on the window)
build\Release\nukora.exe --record run.nkr path\to\game   (--play run.nkr to replay it)
```

The first configure downloads and builds SDL2 unless it's already installed
(vcpkg works too). NES mappers supported (by both programs): 0, 1, 2, 3, 4, 7, 9, 10, 11, 28, 34,
66, 69, 78, 118, 180, which covers most of the licensed library (not MMC5 or the
Konami VRC boards). Saves, states and screenshots go to the same data folder as
the application's. A patch named like the game (`game.bps` or `game.ips` beside
`game.nes`) is applied when the game loads. If it fails to configure, the cores
and their tests are unaffected: leave `NUKORA_BUILD_FRONTEND` off.

Options: `--scale N`, `--fullscreen`, `--stretch`, `--no-pace`, `--mute`,
`--data-dir DIR`, `--set ID=N` (e.g. `--set mmc3_irq=1`), `--threaded` (the
console on its own thread; experimental), `--help`.
