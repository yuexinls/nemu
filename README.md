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
blargg's test ROMs are not included: put them in `nes/tests/roms/blargg/` and
`nes/tests/roms/blargg2/` (otherwise those tests are skipped).

## Play a game (needs SDL2)
```
cmake -B build -DNEMU_BUILD_FRONTEND=ON
cmake --build build --config Release --target nemu
build\Release\nemu.exe path\to\game.nes        (or drop a .nes file on the window)
```
The first configure downloads and builds SDL2 unless it is already installed
(vcpkg works too). Only mapper 0 (NROM) games run so far. No sound yet.
If the frontend fails to configure, the emulator core and all tests are unaffected:
just leave `NEMU_BUILD_FRONTEND` off.

| | keyboard | gamepad |
|---|---|---|
| D-pad | arrows / WASD | D-pad / left stick |
| A / B | X / Z | east,north / south,west |
| Start / Select | Enter / Right Shift | Start / Back |
| Pause / Reset | P / R | |
| Save / load state | F5 / F8 (slot 1-4: keys 1-4) | |
| Fast-forward | hold Tab | |
| Fullscreen / screenshot | F11 / F12 | |
| Quit | Esc | |

Options: `--scale N`, `--fullscreen`, `--stretch`, `--no-pace`, `--help`.
