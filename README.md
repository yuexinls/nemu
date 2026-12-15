# Nemu

An accuracy-first emulator in C++20 for Nintendo consoles, verified against
test ROMs. It runs NES games today; the multi-console groundwork (a common core
interface, a core registry, a threaded emulation host) is in place for the
SNES and later systems.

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

## Play a game in the Qt shell (needs Qt 6.4+; SDL2 for sound and gamepads)
```
cmake -B build -DNEMU_BUILD_QT=ON -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/msvc2022_64"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build\frontend\qt\Release\nemu-qt.exe [path\to\game.nes]
```
One window with menus (File, Emulation, View, Help); open a game from the File
menu (Ctrl+O) or drop it on the window. The keys are those of the table below,
except that Esc only leaves fullscreen and Ctrl+Q quits. On Windows the build
copies Qt's DLLs, plugins and QML modules beside `nemu-qt.exe` (windeployqt), so
it starts from Explorer. Options: `--fullscreen`, `--stretch`, `--mute`,
`--set ID=N`, `--no-pace`, `--help`. Add `-DNEMU_BUILD_FRONTEND=ON` to build the
SDL program below as well. (`--target nemu_qt` builds only the program, not
its test `qt_shell_test`; ctest then reports that test as "Not Run".)

## Play a game in the SDL program (needs SDL2)
```
cmake -B build -DNEMU_BUILD_FRONTEND=ON
cmake --build build --config Release --target nemu
build\Release\nemu.exe path\to\game.nes        (or drop a .nes file on the window)
```
The first configure downloads and builds SDL2 unless it is already installed
(vcpkg works too). Supported mappers: 0, 1, 2, 3, 4, 7, 9, 10, 11, 28, 34, 66,
69, 78, 118, 180, which covers most of the licensed library (not MMC5 or the
Konami VRC boards). Battery saves are kept in a `.sav` file beside the ROM.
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
| Fullscreen / screenshot | F11 / F12 | |
| Quit | Esc | |

Options: `--scale N`, `--fullscreen`, `--stretch`, `--no-pace`, `--mute`,
`--set ID=N` (a core option, e.g. `--set mmc3_irq=1`), `--threaded` (run the
console on its own thread; experimental), `--help`.

## License
Mozilla Public License 2.0 (https://mozilla.org/MPL/2.0/).
