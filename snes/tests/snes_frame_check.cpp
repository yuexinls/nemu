// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs a ROM for a number of frames and checks the picture against a CRC-32
// (or writes the picture, to look at it):
//   snes_frame_check <rom.sfc> [--frames N] [--crc XXXXXXXX] [--png out.png]
//                    [--press HEX [--hold N]]  (pad 1, JOY1 bits, from frame 30)
// The CRCs come from pictures checked against PeterLemon's own screenshots;
// they guard the renderer against regressions.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "frontend/png.h"
#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {

u32 crc32(const u8* data, size_t n, u32 crc = 0) {
  crc = ~crc;
  for (size_t i = 0; i < n; ++i) {
    crc ^= data[i];
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <rom.sfc> [--frames N] [--crc XXXXXXXX] [--png out.png] [--press HEX [--hold N]]\n",
                 argv[0]);
    return 2;
  }
  int frames = 120, hold = 1 << 30;
  long long expected = -1;  // (long long: Windows' long is 32 bits, too small for a CRC)
  unsigned press = 0;
  std::string png;
  for (int i = 2; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--frames")) frames = std::atoi(argv[i + 1]);
    else if (!std::strcmp(argv[i], "--crc")) expected = std::strtoll(argv[i + 1], nullptr, 16);
    else if (!std::strcmp(argv[i], "--png")) png = argv[i + 1];
    else if (!std::strcmp(argv[i], "--press")) press = static_cast<unsigned>(std::strtoul(argv[i + 1], nullptr, 16));
    else if (!std::strcmp(argv[i], "--hold")) hold = std::atoi(argv[i + 1]);
  }
  std::ifstream in(argv[1], std::ios::binary);
  std::vector<u8> rom((std::istreambuf_iterator<char>(in)), {});
  auto snes = std::make_unique<Snes>();
  std::string error;
  if (rom.empty() || !snes->load(rom, error)) {
    std::fprintf(stderr, "%s: %s\n", argv[1], rom.empty() ? "cannot read" : error.c_str());
    return 2;
  }
  for (int f = 0; f < frames; ++f) {
    snes->cpu().pad(0).buttons = static_cast<u16>(f >= 30 && f < 30 + hold ? press : 0);
    snes->run_frame();
  }
  const Ppu& p = snes->ppu();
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
  std::printf("%s: %dx%d after %d frames, CRC %08X\n", argv[1], w, h, frames, crc);
  if (expected >= 0 && crc != static_cast<u32>(expected)) {
    std::printf("FAILED: expected %08llX\n", expected);
    return 1;
  }
  return 0;
}
