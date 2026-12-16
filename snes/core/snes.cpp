// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/snes.h"

namespace emu::snes {

bool Snes::load(std::vector<u8> rom, std::string& error, std::optional<Region> region) {
  if (!cart_.load(std::move(rom), error)) return false;
  region_ = region.value_or(cart_.region());
  power();
  return true;
}

void Snes::power() {
  wram_.fill(0x55);  // (hardware: whatever the DRAM held; bsnes' choice)
  wram_addr_ = 0;
  apu_in_ = {0, 0, 0, 0};
  apu_out_ = {0xAA, 0xBB, 0, 0};  // the SPC700 boot ROM's "ready"
  ppu_.power();
  cpu_.power(region_);
}

void Snes::reset() {
  wram_addr_ = 0;
  apu_out_ = {0xAA, 0xBB, 0, 0};
  ppu_.reset();
  cpu_.reset();
}

void Snes::run_frame() {
  const u64 frame = cpu_.frames();
  while (cpu_.frames() == frame) cpu_.core().step();
}

u8 Snes::read_a(u32 addr, u8 open_bus) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) return wram_[(bank & 1) << 16 | a];
  if (!(bank & 0x40)) {  // banks $00-$3F, $80-$BF: the system area below $8000
    if (a < 0x2000) return wram_[a];
    if (a >= 0x2100 && a < 0x2200) return read_b(u8(a), open_bus);
    if (a >= 0x4000 && a < 0x4400) {
      if (a == 0x4016 || a == 0x4017 || (a >= 0x4200 && a < 0x4220) || a >= 0x4300) return cpu_.io_read(u16(a));
      return open_bus;
    }
  }
  u8 v;
  return cart_.read(addr, v) ? v : open_bus;
}

void Snes::write_a(u32 addr, u8 data) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) {
    wram_[(bank & 1) << 16 | a] = data;
    return;
  }
  if (!(bank & 0x40)) {
    if (a < 0x2000) {
      wram_[a] = data;
      return;
    }
    if (a >= 0x2100 && a < 0x2200) {
      write_b(u8(a), data);
      return;
    }
    if (a >= 0x4000 && a < 0x4400) {
      if (a == 0x4016 || (a >= 0x4200 && a < 0x4220) || a >= 0x4300) cpu_.io_write(u16(a), data);
      return;
    }
  }
  cart_.write(addr, data);
}

u8 Snes::read_b(u8 reg, u8 open_bus) {
  if (reg < 0x40) return ppu_.read(reg, open_bus);
  if (reg < 0x80) return apu_out_[reg & 3];
  if (reg == 0x80) {  // WMDATA
    const u8 v = wram_[wram_addr_];
    wram_addr_ = (wram_addr_ + 1) & 0x1FFFF;
    return v;
  }
  return open_bus;  // ($2181-$2183 are write-only; $2184-$21FF: nothing)
}

void Snes::write_b(u8 reg, u8 data) {
  if (reg < 0x40) {
    ppu_.write(reg, data);
    return;
  }
  if (reg < 0x80) {
    // (M15 stand-in for the APU: each port answers what the CPU wrote to it,
    // which is all the boot ROM's upload loop checks.)
    apu_in_[reg & 3] = data;
    apu_out_[reg & 3] = data;
    return;
  }
  switch (reg) {
    case 0x80:
      wram_[wram_addr_] = data;
      wram_addr_ = (wram_addr_ + 1) & 0x1FFFF;
      break;
    case 0x81: wram_addr_ = (wram_addr_ & 0x1FF00) | data; break;
    case 0x82: wram_addr_ = (wram_addr_ & 0x100FF) | u32(data) << 8; break;
    case 0x83: wram_addr_ = (wram_addr_ & 0x0FFFF) | u32(data & 1) << 16; break;
    default: break;
  }
}

void Snes::serialize(Archive& ar) {
  cart_.serialize(ar);
  ar.io(wram_);
  ar.io(wram_addr_);
  ar.io(apu_in_);
  ar.io(apu_out_);
  ppu_.serialize(ar);
  cpu_.serialize(ar);
}

}  // namespace emu::snes
