// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs a game through power cycles, keeping its battery RAM and its clock's
// file between them (as the frontend's .srm and .rtc), with buttons pressed
// on each boot; then checks the last frame's CRC.
//
// For the user's own games (not in Nukora): Tengai Makyou Zero's first start
// is the SPC7110 check program (A: run it; power cycle), "backup broken"
// (B: set it up; power cycle), then its clock-setting screen.
//
//   snes_power_cycle_check <rom> --boot FRAMES[:HEX@FROM-TO] ... [--firmware FILE] [--crc XXXXXXXX] [--png out.png]
//
// The clock is given a fixed time (2026-12-17 20:00), two minutes later each boot.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "common/patch.h"
#include "frontend/png.h"
#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {
struct Boot {
  int frames = 0;
  unsigned buttons = 0;
  int from = 0, to = 0;
};
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <rom> --boot FRAMES[:HEX@FROM-TO] ... [--crc XXXXXXXX] [--png out.png]\n", argv[0]);
    return 2;
  }
  std::vector<Boot> boots;
  long long expected = -1;
  std::string png, firmware;
  for (int i = 2; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--boot")) {
      Boot b;
      if (std::sscanf(argv[i + 1], "%d:%x@%d-%d", &b.frames, &b.buttons, &b.from, &b.to) < 1) return 2;
      boots.push_back(b);
    } else if (!std::strcmp(argv[i], "--crc")) {
      expected = std::strtoll(argv[i + 1], nullptr, 16);
    } else if (!std::strcmp(argv[i], "--firmware")) {
      firmware = argv[i + 1];
    } else if (!std::strcmp(argv[i], "--png")) {
      png = argv[i + 1];
    }
  }
  std::ifstream in(argv[1], std::ios::binary);
  std::vector<u8> rom((std::istreambuf_iterator<char>(in)), {});
  std::vector<u8> fw;
  if (!firmware.empty()) {
    std::ifstream f(firmware, std::ios::binary);
    fw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  std::vector<u8> sram, rtc;
  std::unique_ptr<Snes> s;
  for (size_t n = 0; n < boots.size(); ++n) {
    s = std::make_unique<Snes>();
    if (!fw.empty()) s->set_dsp_firmware(fw);
    std::string error;
    if (rom.empty() || !s->load(rom, error)) {
      std::fprintf(stderr, "%s: %s\n", argv[1], rom.empty() ? "cannot read" : error.c_str());
      return 2;
    }
    Spc7110* chip = s->spc7110();
    if (chip && chip->has_rtc()) chip->set_time(20804LL * 86400 + 20 * 3600 + s64(n) * 120);
    if (n) {
      std::copy(sram.begin(), sram.end(), s->cartridge().sram().begin());
      if (chip && chip->has_rtc()) std::copy(rtc.begin(), rtc.end(), chip->rtc().file());
    }
    const Boot& b = boots[n];
    for (int f = 0; f < b.frames; ++f) {
      s->cpu().pad(0).buttons = static_cast<u16>(f >= b.from && f < b.to ? b.buttons : 0);
      s->run_frame();
    }
    sram = s->cartridge().sram();
    if (chip && chip->has_rtc()) rtc.assign(chip->rtc().file(), chip->rtc().file() + EpsonRtc::kFileSize);
  }
  const Ppu& p = s->ppu();
  const int w = p.frame_width(), h = p.frame_height();
  u32 crc = crc32(reinterpret_cast<const u8*>(&w), sizeof w);
  crc = crc32(reinterpret_cast<const u8*>(&h), sizeof h, crc);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const u32 c = p.frame()[y * w + x];
      const u8 rgb[3] = {static_cast<u8>(c >> 16), static_cast<u8>(c >> 8), static_cast<u8>(c)};
      crc = crc32(rgb, 3, crc);
    }
  if (!png.empty() && !frontend::write_png(png, p.frame(), w, h)) std::fprintf(stderr, "cannot write %s\n", png.c_str());
  std::printf("%s: %zu boots, %dx%d, CRC %08X\n", argv[1], boots.size(), w, h, crc);
  if (expected >= 0 && crc != static_cast<u32>(expected)) {
    std::printf("FAILED: expected %08llX\n", expected);
    return 1;
  }
  return 0;
}
