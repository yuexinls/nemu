// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "common/archive.h"
#include "common/types.h"
#include "snes/core/cartridge.h"
#include "snes/core/cpu.h"
#include "snes/core/ppu.h"

namespace emu::snes {

// The SNES: the 5A22 (CPU), the PPUs, 128 KiB of work RAM and the cartridge,
// joined by the A bus (24-bit addresses) and the B bus ($2100-$21FF).
// M15: no picture or sound yet; the APU is four ports that answer like its
// boot ROM's upload loop (M16 replaces them with the SPC700). The Console
// adapter for the frontend comes in M18.
class Snes {
 public:
  Snes() : cpu_(*this, ppu_) { ppu_.attach(cpu_); }

  // `region`: forced, else the cartridge's.
  bool load(std::vector<u8> rom, std::string& error, std::optional<Region> region = std::nullopt);
  void power();
  void reset();
  void run_frame();  // until the next frame starts (V wraps to 0)

  // The A bus (what a 24-bit address reaches) and the B bus ($21rr).
  u8 read_a(u32 addr, u8 open_bus);
  void write_a(u32 addr, u8 data);
  u8 read_b(u8 reg, u8 open_bus);
  void write_b(u8 reg, u8 data);
  static bool is_wram(u32 addr) {
    const u32 bank = addr >> 16;
    return bank == 0x7E || bank == 0x7F || (!(bank & 0x40) && (addr & 0xFFFF) < 0x2000);
  }

  Cpu& cpu() { return cpu_; }
  Ppu& ppu() { return ppu_; }
  Cartridge& cartridge() { return cart_; }
  std::array<u8, 0x20000>& wram() { return wram_; }
  Region region() const { return region_; }

  void serialize(Archive& ar);

 private:
  Cartridge cart_;
  Ppu ppu_;
  Cpu cpu_;
  Region region_ = Region::Ntsc;
  std::array<u8, 0x20000> wram_{};
  u32 wram_addr_ = 0;  // WMADD, 17 bits
  std::array<u8, 4> apu_in_{}, apu_out_{};
};

}  // namespace emu::snes
