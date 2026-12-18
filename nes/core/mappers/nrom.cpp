// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper 0 (NROM): no bank switching. 16 KB PRG is mirrored into both halves
// of $8000-$FFFF; 32 KB fills it. CHR is 8 KB ROM or RAM.
#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

class Nrom final : public Mapper {
 public:
  using Mapper::Mapper;
  const char* name() const override { return "NROM"; }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      value = cart_.prg_rom[(addr - 0x8000u) % cart_.prg_rom.size()];
      return true;
    }
    if (addr >= 0x6000 && !cart_.prg_ram.empty()) {
      value = cart_.prg_ram[(addr - 0x6000u) % cart_.prg_ram.size()];
      return true;
    }
    return false;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x6000 && addr < 0x8000 && !cart_.prg_ram.empty())
      cart_.prg_ram[(addr - 0x6000u) % cart_.prg_ram.size()] = value;
  }

  u8 ppu_read(u16 addr) override { return chr_read(0, 0x2000, addr); }
  void ppu_write(u16 addr, u8 value) override { chr_write(0, 0x2000, addr, value); }
};

}  // namespace

std::unique_ptr<Mapper> make_nrom(CartData& cart) { return std::make_unique<Nrom>(cart); }

}  // namespace emu::nes
