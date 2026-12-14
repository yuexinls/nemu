# Nemu

A Nintendo emulator in C++20, built accuracy-first and verified against test ROMs.
(Working name. First of a planned series of Nintendo console emulators.)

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

## Play a game (needs SDL2)
```
cmake -B build -DNEMU_BUILD_FRONTEND=ON
cmake --build build --config Release --target nemu
build\Release\nemu.exe path\to\game.nes        (or drop a .nes file on the window)
```
The first configure downloads and builds SDL2 unless it is already installed
(vcpkg works too). Supported mappers: 0, 1, 2, 3, 4, 7, 9, 10, 11, 28, 34, 66,
69, 78, 118, 180, which covers most of the licensed library (not MMC5 or the
Konami VRC boards). Battery saves are kept in a `.sav` file beside the ROM.
Sound is on by default (M mutes, `--mute` starts muted; silent while
fast-forwarding).
If the frontend fails to configure, the emulator core and all tests are unaffected:
just leave `NEMU_BUILD_FRONTEND` off.

| | keyboard | gamepad |
|---|---|---|
| D-pad | arrows / WASD | D-pad / left stick |
| A / B | X / Z | east,north / south,west |
| Start / Select | Enter / Right Shift | Start / Back |
| Pause / Reset | P / R | |
| Mute | M | |
| Save / load state | F5 / F8 (slot 1-4: keys 1-4) | |
| Fast-forward | hold Tab | |
| Fullscreen / screenshot | F11 / F12 | |
| Quit | Esc | |

Options: `--scale N`, `--fullscreen`, `--stretch`, `--no-pace`, `--mute`, `--help`.

## License
Mozilla Public License 2.0 (https://mozilla.org/MPL/2.0/).
