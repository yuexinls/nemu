// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Nukora desktop frontend: command line + wiring. All behaviour is in frontend/app.cpp.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#include "frontend/app.h"
#include "frontend/sdl/sdl_platform.h"
#include "frontend/cores.h"
#include "frontend/paths.h"

namespace {

void usage(const char* argv0) {
  std::printf(
      "Nukora - Nintendo console emulator (NES, SNES)\n"
      "\n"
      "usage: %s [options] [game]\n"
      "  --scale N       initial window size = N x 256x240 (default 3)\n"
      "  --fullscreen    start in fullscreen\n"
      "  --stretch       fill the window instead of pixel-perfect integer scaling\n"
      "  --no-pace       do not hold 60 fps (run as fast as possible)\n"
      "  --mute          start with the sound off (M toggles it)\n"
      "  --set ID=N      core option ID to choice N, e.g. --set mmc3_irq=1\n"
      "  --threaded      run the console on its own thread (experimental)\n"
      "  --record FILE   record your input from power-on to FILE (.nkr), until you quit\n"
      "  --play FILE     replay a recording (FILE.nkr) of the game, and say if it matched\n"
      "  --data-dir DIR  where saves, states and screenshots go\n"
      "                  (default: %%APPDATA%%\\Nukora on Windows, ~/.local/share/Nukora on Linux)\n"
      "  --help\n"
      "\n"
      "You can also drop a game file onto the window.\n"
      "\n"
      "controls          keyboard                     gamepad\n"
      "  D-pad           arrows or WASD               D-pad / left stick\n"
      "  A / B           X / Z                        B,Y / A,X (south/west = B, east/north = A)\n"
      "  Start / Select  Enter / Right Shift          Start / Back\n"
      "  Pause           P                            Reset: R\n"
      "  Mute            M\n"
      "  Save/Load state F5 / F8 (slot 1-4: keys 1-4) Fast-forward: hold Tab\n"
      "  Fullscreen      F11                          Screenshot: F12 (.bmp)\n"
      "  Quit            Esc\n",
      argv0);
}

}  // namespace

int main(int argc, char** argv) {
  emu::frontend::SdlPlatform::Config config;
  emu::frontend::App::Options options;
  std::string rom, record, play;
  options.data_dir = emu::frontend::default_data_dir();  // empty if unknown: beside the game
  options.organized = true;
  options.import_beside_game = true;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      usage(argv[0]);
      return 0;
    } else if (arg == "--scale" && i + 1 < argc) {
      config.scale = std::atoi(argv[++i]);
      if (config.scale < 1 || config.scale > 16) {
        std::fprintf(stderr, "--scale must be between 1 and 16\n");
        return 2;
      }
    } else if (arg == "--fullscreen") {
      config.fullscreen = true;
    } else if (arg == "--stretch") {
      config.integer_scale = false;
    } else if (arg == "--no-pace") {
      options.pace = false;
    } else if (arg == "--mute") {
      options.mute = true;
    } else if (arg == "--threaded") {
      options.threaded = true;
    } else if (arg == "--record" && i + 1 < argc) {
      record = argv[++i];
    } else if (arg == "--play" && i + 1 < argc) {
      play = argv[++i];
    } else if (arg == "--data-dir" && i + 1 < argc) {
      options.data_dir = argv[++i];
    } else if (arg == "--set" && i + 1 < argc) {
      const std::string kv = argv[++i];
      const size_t eq = kv.find('=');
      if (eq == std::string::npos || eq == 0) {
        std::fprintf(stderr, "--set wants ID=N, e.g. --set mmc3_irq=1\n");
        return 2;
      }
      options.core_options.emplace_back(kv.substr(0, eq), std::atoi(kv.c_str() + eq + 1));
    } else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "unknown option: %s (try --help)\n", arg.c_str());
      return 2;
    } else {
      rom = arg;
    }
  }

  try {
    emu::frontend::SdlPlatform platform(config);
    emu::CoreRegistry cores;
    emu::frontend::register_cores(cores);
    emu::frontend::App app(platform, cores, options);
    if (!rom.empty() && !app.load_rom(rom)) return 1;  // the error was already shown to the user
    if ((!record.empty() || !play.empty()) && rom.empty()) {
      std::fprintf(stderr, "--record and --play need the game too\n");
      return 2;
    }
    if (!record.empty() && !app.session().record_movie(record)) return 1;
    if (!play.empty() && !app.session().play_movie(play)) return 1;
    app.run();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "fatal: %s\n", e.what());
    return 1;
  }
  return 0;
}
