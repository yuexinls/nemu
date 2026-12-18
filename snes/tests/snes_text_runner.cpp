// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs a SNES test ROM headless and reads what it prints. Before the PPU
// draws (M18), test ROMs that write text as tile numbers into a BG tilemap
// (ASCII tiles, as gilyon's cputest does) can be read straight from VRAM.
//
//   snes_text_runner rom.sfc --pass "Success" [--fail "Failed"] [--frames N]
//                    [--press-a "Press A"] [--bg N] [--print] [--run-all] [--transcript]
// --run-all: always run the N frames, then judge the last screen (for ROMs
// that go through many screens and stop on the first failure).
// --transcript: print every line that was ever on screen, in order (for
// consoles that scroll results away).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {

// The tilemap of BG `bg` (0-3), as text: tiles 0x20-0x7E are their character.
std::string screen_text(Snes& snes, int bg) {
  const u8 sc = snes.ppu().reg(u8(0x07 + bg));
  const u16 base = u16((sc & 0xFC) << 8);
  // In screen order: the first row shown is where the vertical scroll points
  // (consoles that print and scroll wrap around the 32-row tilemap).
  const int top = ((snes.ppu().bg_vofs(bg) + 1) >> 3) & 31;
  std::string out;
  for (int i = 0; i < 32; ++i) {
    const int row = (top + i) & 31;
    std::string line;
    for (int col = 0; col < 32; ++col) {
      const u16 entry = snes.ppu().vram()[(base + row * 32 + col) & 0x7FFF];
      const u8 tile = u8(entry & 0xFF);
      line += (tile >= 0x20 && tile < 0x7F) ? char(tile) : ' ';
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out += '\n';
  }
  while (out.size() > 1 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n') out.pop_back();
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s rom.sfc --pass TEXT [--fail TEXT] [--frames N] [--press-a TEXT] [--bg N] [--print]\n",
                 argv[0]);
    return 2;
  }
  std::string pass, fail, press;
  int frames = 600, bg = 0;
  bool print = false, run_all = false, transcript = false;
  std::vector<std::string> seen;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (arg == "--pass") pass = next();
    else if (arg == "--fail") fail = next();
    else if (arg == "--press-a") press = next();
    else if (arg == "--frames") frames = std::stoi(next());
    else if (arg == "--bg") bg = std::stoi(next());
    else if (arg == "--print") print = true;
    else if (arg == "--run-all") run_all = true;
    else if (arg == "--transcript") transcript = true;
  }
  std::ifstream in(argv[1], std::ios::binary);
  if (!in) {
    std::fprintf(stderr, "cannot open %s\n", argv[1]);
    return 2;
  }
  std::vector<u8> rom((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  Snes snes;
  std::string error;
  if (!snes.load(std::move(rom), error)) {
    std::fprintf(stderr, "%s: %s\n", argv[1], error.c_str());
    return 2;
  }

  std::string text;
  int presses = 0, hold = 0;
  for (int f = 0; f < frames; ++f) {
    snes.run_frame();
    if (f % 4 != 3 && f != frames - 1) continue;
    if (run_all && f != frames - 1) continue;
    text = screen_text(snes, bg);
    if (transcript) {
      size_t start = 0;
      while (start < text.size()) {
        const size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && std::find(seen.begin(), seen.end(), line) == seen.end()) seen.push_back(line);
        if (end == std::string::npos) break;
        start = end + 1;
      }
    }
    if (!fail.empty() && text.find(fail) != std::string::npos) {
      if (transcript)
        for (const std::string& line : seen) std::printf("  %s\n", line.c_str());
      std::printf("%s: FAILED after %d frames:\n%s\n", argv[1], f + 1, text.c_str());
      return 1;
    }
    if (!pass.empty() && text.find(pass) != std::string::npos) {
      if (print) std::printf("%s\n", text.c_str());
      std::printf("%s: passed after %d frames (%d presses of A)\n", argv[1], f + 1, presses);
      return 0;
    }
    // Press A (for a few frames, then release) when the ROM asks.
    if (hold > 0) {
      if (--hold == 0) snes.cpu().pad(0).buttons = 0;
    } else if (!press.empty() && text.find(press) != std::string::npos) {
      snes.cpu().pad(0).buttons = 0x0080;  // A
      hold = 3;
      ++presses;
    }
  }
  if (transcript) {
    std::printf("transcript:\n");
    for (const std::string& line : seen) std::printf("  %s\n", line.c_str());
  }
  std::printf("%s: no result after %d frames; the screen:\n%s\n", argv[1], frames, text.c_str());
  return 1;
}
