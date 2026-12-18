// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Builds tiny in-memory iNES images for tests.
#include <vector>

#include "common/types.h"

namespace test {

// NROM-128 image: `code` is placed at $8000, vectors at $FFFA.
inline std::vector<emu::u8> make_nrom(const std::vector<emu::u8>& code, emu::u16 nmi = 0x8100,
                                      emu::u16 reset = 0x8000, emu::u16 irq = 0x8200,
                                      const std::vector<std::pair<emu::u16, std::vector<emu::u8>>>&
                                          extra = {},
                                      const std::vector<emu::u8>& chr = {}) {
  std::vector<emu::u8> rom = {'N', 'E', 'S', 0x1A, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  std::vector<emu::u8> prg(16384, 0xEA);  // fill with NOP
  for (size_t i = 0; i < code.size(); ++i) prg[i] = code[i];
  for (const auto& [addr, bytes] : extra)
    for (size_t i = 0; i < bytes.size(); ++i) prg[(addr - 0x8000) + i] = bytes[i];
  prg[0x3FFA] = nmi & 0xFF;   prg[0x3FFB] = nmi >> 8;
  prg[0x3FFC] = reset & 0xFF; prg[0x3FFD] = reset >> 8;
  prg[0x3FFE] = irq & 0xFF;   prg[0x3FFF] = irq >> 8;
  rom.insert(rom.end(), prg.begin(), prg.end());
  std::vector<emu::u8> chr_rom(8192, 0);
  for (size_t i = 0; i < chr.size() && i < chr_rom.size(); ++i) chr_rom[i] = chr[i];
  rom.insert(rom.end(), chr_rom.begin(), chr_rom.end());
  return rom;
}

}  // namespace test
