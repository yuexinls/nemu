# Nukora

Nukora is a completely free, open-source emulator for Nintendo consoles that focuses on accuracy above everything else: games should behave the way they do on real hardware, down to even the weirdest timing tricks some of them rely on! Every part of it is checked against test programs written for the original consoles.

The name blends three ideas: luck (運, *un*), fortune (福, *fuku*) and the sky
(空, *sora*), a little bit of a nod to the usual reading of "Nintendo" (*leave luck to heaven*)

## What it plays

| Console | Status |
| --- | --- |
| **NES / Famicom** | Most of the licensed library (`.nes`) |
| **SNES / Super Famicom** | Almost the whole library (`.sfc`, `.smc`), including games with extra chips in the cartridge, like Star Fox, Star Ocean, Mega Man X2 and X3 or Tengai Makyou Zero. Some super rare add-ons (the Super Game Boy, Satellaview, Sufami Turbo and two rare chips) aren't supported yet |
| Game Boy / Game Boy Color | Next (v0.6.0) |
| Game Boy Advance, Nintendo 64 | Later (see the roadmap below) |

Nukora does not come with any games. Please play the ones you actually own...

## What you get

- **A game library.** Point Nukora at your game folders. It lists your games
  with the time you've played and when you last played, and can download their
  real names and box art. You can search the games, sort them, favorite them, and hide them.
- **Save states** with a picture of the moment, screenshots, and
  battery saves that just work, including cartridges with a clock.
- **RetroAchievements.** Sign in, and achievements pop up as you earn them while playing.
- **Cheats** (Game Genie, Pro Action Replay and RAM codes) and mods (IPS
  and BPS patches which are applied in order; the game file itself is never changed).
- **Input recordings and a run timer**, the groundwork for speedrunning:
  you can record a run from powering on (Emulation > Start a recording) and replay it
  exactly, frame for frame. The timer counts the console's own frames so
  slowdown counts as it normally would on real hardware (View > Show the timer).
- **Keyboard and gamepad** controls you can remap, fullscreen, integer
  scaling, the original TV pixel shape and other smoothing options.

## Getting started

**Windows:** download the latest `Nukora-...-windows-x64.zip` from the
Releases page, unzip it anywhere and run `nukora-qt.exe`. There is nothing more to
install. Nukora isn't signed yet, so Windows SmartScreen is maybe going to warn you
the first time: just choose *More info*, then *Run anyway*.

**Linux** (and anyone who wants the newest code): build it from source, see
[CONTRIBUTING.md](CONTRIBUTING.md).

1. Start Nukora and add the folders where your games are (**File > Add a game
   folder...**).
2. Double-click a game to play. **Ctrl+L** brings you back to the library.
3. Change the picture, sound, and controls in **File > Settings...**.

### Games that need a firmware file

A few cartridges contain a small processor running its own program, which
Nukora runs too. That program (the firmware) isn't included: copy it from a
cartridge you own, and put the file in the `firmware` folder inside Nukora's
data folder (see below). If a file is missing, Nukora is going to tell you which one.

| File | Games |
| --- | --- |
| `dsp1b.rom` | Pilotwings, Super Mario Kart and other DSP-1 games |
| `dsp2.rom`, `dsp3.rom`, `dsp4.rom` | Dungeon Master, SD Gundam GX, Top Gear 3000 |
| `cx4.rom` | Mega Man X2, Mega Man X3 |
| `st010.rom` | F1 ROC II: Race of Champions |
| `st011.rom` | Hayazashi Nidan Morita Shougi |

### Where your files are kept

Saves, save states, screenshots, the library, and your settings all live under
one folder:

- Windows: `%APPDATA%\Nukora` (Win+R)
- Linux: `~/.local/share/Nukora`

**Portable mode:** put an empty file named `portable.txt` next to
`nukora-qt.exe`, and everything stays in a `data` folder next to the program
instead (can be quite handy on a USB stick).

If you used Nukora under its working title, *Nemu*, your old folder is moved
to the new place the first time you start it, so you can keep everything.

## Controls

| | Keyboard | Gamepad |
| --- | --- | --- |
| D-pad | Arrows / WASD | D-pad / left stick |
| A / B | X / Z (also V / C) | East, north / south, west |
| Start / Select | Enter / Right Shift | Start / Back |
| Pause / Reset | P / R | |
| Mute | M | |
| Save / load state | F5 / F8 (slots 1-4: keys 1-4) | |
| Fast-forward | Hold Tab | |
| Fullscreen / screenshot | F11 / F12 | |
| Leave fullscreen / quit | Esc / Ctrl+Q | |

Every key and button can be changed in **File > Settings... > Controls**.

## Roadmap

| Version | What's in it |
| --- | --- |
| **v0.5.0** (current) | The SNES with its cartridge chips; groundwork for speedrunning and ready-to-run downloads |
| v0.6.0 | Game Boy and Game Boy Color |
| v0.7.0 | A complete visual overhaul of the application; the Super Game Boy and a race mode for speedrunning |
| v0.8.0 | Game Boy Advance |
| v0.9.0 | Polish; website and donation page (nothing is gatekept behind a paywall) |
| **v1.0** | Nintendo 64; more polish and the bugs you report |

Speedrunning is going to be a big part of the whole thing: input recordings that replay exactly the same on any computer (there since v0.5.0), and a race mode, so that contests can be run in complete fairness in Nukora.

## Contributing

Building Nukora, running its test suite, and the test ROMs it uses are all
described in [CONTRIBUTING.md](CONTRIBUTING.md). How each part of the
emulation works, and why, is in [NOTES.md](NOTES.md).

## License

Mozilla Public License 2.0 (https://mozilla.org/MPL/2.0/).
