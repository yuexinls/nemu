# Nemu

An accuracy-first emulator in C++20 for Nintendo consoles, verified against
test ROMs. It runs NES games, and SNES games (`.sfc`/`.smc`), including those with a
Super FX, SA-1, S-DD1, SPC7110, OBC-1, CX4, ST010/ST011 or DSP-1 to DSP-4 chip
in the cartridge (the DSPs, the CX4 and the ST010/ST011 need their firmware file
in Nemu's firmware folder); games with other chips (ST018, S-RTC, Super Game
Boy, ...) are refused by name. The Game Boy comes next, then the GBA and the N64.

Also, most of the emulator code is 95% vibed by Claude so… yeah.

## Run the tests
```
cmake -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```
After extracting a new zip over an old tree, **delete `build/` first** (see NOTES.md).
Test ROMs are not included (their tests are skipped when missing). Put the
`.nes` files, flat, in `nes/tests/roms/blargg/` (CPU suite), `blargg2/` (PPU
suite), `blargg3/` (mmc3_test) and `holymapperel/` (Holy Mapperel's `testroms`).
The accuracy-pass suites go in `nes/tests/roms/blargg4/<suite name>/`, one
folder per nes-test-roms suite, with any `rom_singles` moved up into it.

The SNES CPU (65C816) is checked against Tom Harte's SingleStepTests, 2.6 GB
of JSON that are not included either. To run them (about 15 s in Release):
```
git clone --depth 1 https://github.com/SingleStepTests/65816 snes/tests/data/65816
cmake -B build
```
(or point `-DNEMU_65816_TESTS_DIR=` at another copy's `v1` folder). The SPC700's
suite (81 MB) works the same way:
```
git clone --depth 1 https://github.com/SingleStepTests/spc700 snes/tests/data/spc700
```

SNES test ROMs (not included) go in `snes/tests/roms/`: gilyon's
`cputest-basic.sfc` and `cputest-full.sfc` in `cputest/` and `spctest.sfc` in
`spctest/` (from the releases of github.com/gilyon/snes-tests), and
PeterLemon's `CPU*.sfc` and `SPC700*.sfc` files, flat, in `peterlemon/` (from
CPUTest/CPU and CPUTest/SPC700 in github.com/PeterLemon/SNES). blargg's SNES APU tests (`spc_smp.sfc`, `spc_timer.sfc`,
`spc_mem_access_times.sfc`, `spc_dsp6.sfc`) go in `blargg/`. PeterLemon's PPU
demos go, flat, in `peterlemon/ppu/` (the `.sfc` files from PPU/ in his
repository, and Games/MonsterFarmJump): their pictures are checked by CRC.
With `dsp1b.rom` (the DSP-1's firmware, which Nemu does not include) in
`snes/tests/firmware/`, `snes_dsp1_test` runs the chip's own program.
PeterLemon's Super FX tests (his `CHIP/GSU` folder: the `GSUTest` ROMs and
the 2/4/8BPP demos) go, flat, in `peterlemon/gsu/`.
undisbeliever's snes-test-roms (build them with their `make`, which needs the
bass-untech submodule) go, flat, in `undisbeliever/` (the `.sfc` files from
`bin/`); the ones CMakeLists.txt names are checked the same way.

`snes_spc_play music.spc [seconds] [out.wav]` (an .spc file, or a ROM, which
runs the whole console) writes a 32040 Hz stereo WAV. `snes_frame_check
game.sfc --frames N --png out.png` saves the picture after N frames.

## Play a game in the Qt shell (needs Qt 6.4+ with the Qt SVG module; SDL2 for sound and gamepads)
```
cmake -B build -DNEMU_BUILD_QT=ON -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
build\frontend\qt\Release\nemu-qt.exe [path\to\game.nes]
```
After updating the sources, configure first (`cmake -B build`), then build:
with `--parallel`, a build that has to re-run CMake itself may run it in several
projects at once, which can fail with "MSB8066 Custom build for ...CMakeLists.txt"
(running the build again gets past it).

Qt SVG draws the controllers on the Controls page. It normally comes with the
Qt kit; if CMake reports `Qt6Svg` missing, add "Qt SVG" for the kit in the Qt
Maintenance Tool.

Build speed: `--parallel` builds several projects at once, and each project
compiles its files in parallel (/MP). A rebuild after changes only recompiles
what changed: there is no need to delete `build\` (only when CMake options
change in ways it cannot follow). `-DNEMU_BUILD_TESTS=OFF` skips the ~30 test
programs for a build that is only for playing. The first build compiles SDL from
source (~300 files); with SDL installed (vcpkg) CMake uses it instead.
One window with menus (File, Emulation, View, Help). It opens on the **game
library**: add the folders with your games (File > Add a game folder..., or the
"Folders..." button) and Nemu lists them with a snapshot, the time played and
when you last played. Search (Ctrl+F), sort by name, last played, time played or
recently added, star favorites (they come first), hide games you do not want to
see (right-click). Enter or a double-click plays; Ctrl+L returns to the library.
A game opened with Ctrl+O or dropped on the window joins the list too. Games are
recognized by content, so renaming or moving a file keeps its play time.

Saves, states, screenshots, snapshots, the library and settings all live in one
data folder: `%APPDATA%\Nemu` on Windows (`~/.local/share/Nemu` on Linux),
in `saves\<system>\`, `states\<system>\` and `screenshots\<system>\`. The
first time a game is played, its old `.sav` and state files from beside the ROM
are copied in (the originals are left alone). `--data-dir DIR` uses another folder.

With "Download game names and box art" on (Settings > Library), Nemu
recognizes your games with libretro's game database and shows their box art.
In a game, Emulation > Cheats... takes Game Genie codes (SXIOPO) or RAM codes
(0075:09), Emulation > Mods... (or right-click in the library) applies IPS/BPS
patches in order, and Emulation > Achievements... lists RetroAchievements once
you sign in under Settings > Achievements (softcore; achievements are off while
mods are on). Earned achievements appear as a card with their badge, and in
the library row of their game. The Screenshots tab (next to Library) shows
every screenshot; click one to copy it, open its folder or delete it.

To use your own application icon: `python tools/make_icon.py your_icon.png`
(a square PNG, 256x256 or more), then rebuild.

The keys are those of the table below, except that Esc only leaves fullscreen
and Ctrl+Q quits. File > Settings... (Ctrl+,) changes the picture (whole-pixel
scaling, the NES's 8:7 TV pixel shape, smooth pixels), the volume, and the
controls: click a cell, press a key or gamepad button. All settings are kept
in `settings.ini` in the data folder. On Windows the build copies Qt's DLLs, plugins and QML modules
beside `nemu-qt.exe` (windeployqt), so it starts from Explorer. Options:
`--fullscreen`, `--stretch`, `--mute`, `--set ID=N`, `--no-pace`, `--data-dir DIR`,
`--help`. Add `-DNEMU_BUILD_FRONTEND=ON` to build the SDL program below as well.
(`--target nemu_qt` builds only the program, not its tests; ctest then reports
those as "Not Run".)

## Play a game in the SDL program (needs SDL2)
```
cmake -B build -DNEMU_BUILD_FRONTEND=ON
cmake --build build --config Release --parallel --target nemu
build\Release\nemu.exe path\to\game.nes        (or drop a .nes file on the window)
```
The first configure downloads and builds SDL2 unless it is already installed
(vcpkg works too). Supported mappers: 0, 1, 2, 3, 4, 7, 9, 10, 11, 28, 34, 66,
69, 78, 118, 180, which covers most of the licensed library (not MMC5 or the
Konami VRC boards). Battery saves, states and screenshots go to the same data
folder as the Qt shell's (`--data-dir DIR` to change it).
A patch named like the game (`game.bps` or `game.ips` beside `game.nes`) is
applied when the game loads; the game file itself is never changed.
Sound is on by default (M mutes, `--mute` starts muted; silent while
fast-forwarding).
If the frontend fails to configure, the emulator core and all tests are unaffected:
just leave `NEMU_BUILD_FRONTEND` off.

| | keyboard | gamepad |
|---|---|---|
| D-pad | arrows / WASD | D-pad / left stick |
| A / B | X / Z (also V / C) | east,north / south,west |
| Start / Select | Enter / Right Shift | Start / Back |
| Pause / Reset | P / R | |
| Mute | M | |
| Save / load state | F5 / F8 (slot 1-4: keys 1-4) | |
| Fast-forward | hold Tab | |
| Fullscreen / screenshot (.png) | F11 / F12 | |
| Quit | Esc | |

Options: `--scale N`, `--fullscreen`, `--stretch`, `--no-pace`, `--mute`, `--data-dir DIR`,
`--set ID=N` (a core option, e.g. `--set mmc3_irq=1`), `--threaded` (run the
console on its own thread; experimental), `--help`.

## License
Mozilla Public License 2.0 (https://mozilla.org/MPL/2.0/).
