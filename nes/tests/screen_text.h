// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Reads the text a ROM has drawn on nametable 0, without rendering anything.
// Test ROMs index their font by character code: ASCII for most, with tiles 1-26
// standing for A-Z in the ones that use a compact font (Holy Mapperel).
#include <string>

#include "nes/core/bus.h"

namespace test {

inline std::string scrape_screen(const emu::nes::Bus& bus) {
  std::string out;
  for (int row = 0; row < 30; ++row) {
    std::string line;
    for (int col = 0; col < 32; ++col) {
      const emu::u8 t = bus.ppu().peek_nametable(static_cast<emu::u16>(0x2000 + row * 32 + col));
      if (t >= 0x20 && t < 0x7F) line.push_back(static_cast<char>(t));
      else if (t >= 1 && t <= 26) line.push_back(static_cast<char>('A' + t - 1));
      else line.push_back(' ');
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line + "\n";
  }
  while (out.size() >= 2 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n') out.pop_back();
  return out;
}

}  // namespace test
