// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/cartridge.h"

#include <algorithm>

namespace emu::snes {

// How likely `offset` (the start of a 64-byte header at $xFB0) is the real
// header: the first instruction at the reset vector, the checksum pair, the
// map mode byte. (The scheme most emulators share; bsnes' weights.)
int Cartridge::score_header(u32 offset) const {
  if (rom_.size() < offset + 0x50) return -1;
  const u8* h = rom_.data() + offset;
  const u8 map_mode = h[0x25] & ~0x10;
  const u16 complement = u16(h[0x2C] | h[0x2D] << 8);
  const u16 checksum = u16(h[0x2E] | h[0x2F] << 8);
  const u16 reset = u16(h[0x4C] | h[0x4D] << 8);
  if (reset < 0x8000) return 0;  // $0000-$7FFF of bank 0 is never ROM
  int score = 0;
  const u8 op = rom_[(offset & ~0x7FFFu) | (reset & 0x7FFF)];
  switch (op) {
    case 0x78: case 0x18: case 0x38: case 0x9C: case 0x4C: case 0x5C: score += 8; break;  // sei clc sec stz jmp jml
    case 0xC2: case 0xE2: case 0xAD: case 0xAE: case 0xAC: case 0xAF: case 0xA9: case 0xA2: case 0xA0:
    case 0x20: case 0x22: score += 4; break;
    case 0x40: case 0x60: case 0x6B: case 0xCD: case 0xEC: case 0xCC: score -= 4; break;
    case 0x00: case 0x02: case 0xDB: case 0x42: case 0xFF: score -= 8; break;
    default: break;
  }
  if (u16(checksum + complement) == 0xFFFF) score += 4;
  if (offset == 0x7FB0 && (map_mode == 0x20 || map_mode == 0x22 || map_mode == 0x23)) score += 2;  // ($22: S-DD1, $23: SA-1)
  if (offset == 0xFFB0 && (map_mode == 0x21 || map_mode == 0x2A)) score += 2;  // ($2A: SPC7110)
  if (offset == 0x40FFB0 && map_mode == 0x25) score += 2;
  return std::max(0, score);
}

bool Cartridge::load(std::vector<u8> data, std::string& error) {
  if (data.size() % 1024 == 512) data.erase(data.begin(), data.begin() + 512);  // copier header
  if (data.size() < 0x8000) {
    error = "Too small to be a SNES game";
    return false;
  }
  rom_ = std::move(data);
  int lo = score_header(0x7FB0), hi = score_header(0xFFB0), ex = rom_.size() > 0x400000 ? score_header(0x40FFB0) : -1;
  if (ex >= 0) ex += 4;  // (a ROM this big is more likely ExHiROM than not)
  // ...except an S-DD1 game (Star Ocean: 6 MB), whose LoROM header says so.
  if (ex >= 0 && lo > 0 && (rom_[0x7FD6] >> 4) == 0x4 && (rom_[0x7FD6] & 0x0F) >= 3 && (rom_[0x7FD5] & ~0x10) == 0x22) ex = -1;
  // ...and an SPC7110 game (Far East of Eden Zero: 5 MB), HiROM by its header.
  if (ex >= 0 && hi > 0 && (rom_[0xFFD6] == 0xF5 || rom_[0xFFD6] == 0xF9) && rom_[0xFFBF] == 0x00) ex = -1;
  u32 base = 0x7FB0;
  map_ = Map::LoRom;
  if (hi > lo && hi >= ex) {
    base = 0xFFB0;
    map_ = Map::HiRom;
  } else if (ex > lo && ex > hi) {
    base = 0x40FFB0;
    map_ = Map::ExHiRom;
  }
  header_ = int(base + 0x10);
  const u8* h = rom_.data() + base;
  title_.clear();
  for (int i = 0; i < 21; ++i) {
    const char c = char(h[0x10 + i]);
    title_ += (c >= 0x20 && c < 0x7F) ? c : ' ';
  }
  while (!title_.empty() && title_.back() == ' ') title_.pop_back();
  fast_rom_ = h[0x25] & 0x10;
  chipset_ = h[0x26];
  u8 ram_size = h[0x28];
  // The Super FX's game pak RAM is sized by the expansion RAM byte ($FFBD)
  // instead (32 KiB: 5); boards had at least 32 KiB.
  if ((chipset_ >> 4) == 0x1) ram_size = h[0x0D] >= 5 && h[0x0D] <= 7 ? h[0x0D] : 5;
  sram_.assign(ram_size > 0 && ram_size <= 9 ? size_t(1024) << ram_size : 0, 0xFF);
  if ((chipset_ >> 4) == 0x2 && (chipset_ & 0x0F) >= 3 && sram_.size() < 0x2000) sram_.assign(0x2000, 0xFF);  // (the OBC-1's 8 KiB)
  const u8 country = h[0x29];
  region_ = (country >= 0x02 && country <= 0x0C) ? Region::Pal : Region::Ntsc;
  return true;
}

// `addr` folded into a size that need not be a power of two, as the boards'
// address decoding does (a 3 MB ROM: the last 1 MB repeats).
u32 Cartridge::mirror(u32 addr, u32 size) {
  if (size == 0) return 0;
  u32 base = 0, mask = 1u << 23;
  while (addr >= size) {
    while (!(addr & mask)) mask >>= 1;
    addr -= mask;
    if (size > mask) {
      size -= mask;
      base += mask;
    }
    mask >>= 1;
  }
  return base + addr;
}

u32 Cartridge::rom_offset(u32 addr, bool& ok) const {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  ok = false;
  u32 offset = 0;
  switch (map_) {
    case Map::LoRom:
      if (a >= 0x8000) {
        offset = (bank & 0x7F) << 15 | (a & 0x7FFF);
      } else if ((bank & 0x7F) >= 0x40 && (bank & 0x7F) < 0x70) {
        offset = (bank & 0x7F) << 15 | a;  // (the lower halves of $40-$6F mirror the ROM)
      } else {
        return 0;
      }
      break;
    case Map::HiRom:
      if ((bank & 0x7F) >= 0x40 || a >= 0x8000) offset = (bank & 0x3F) << 16 | a;
      else return 0;
      break;
    case Map::ExHiRom:
      if ((bank & 0x7F) >= 0x40 || a >= 0x8000) offset = ((bank & 0x80) ? 0 : 0x400000) | (bank & 0x3F) << 16 | a;
      else return 0;
      break;
  }
  ok = true;
  return mirror(offset, u32(rom_.size()));
}

bool Cartridge::read(u32 addr, u8& value) const {
  const u32 bank = addr >> 16, a = addr & 0xFFFF, b = bank & 0x7F;
  // Battery RAM first: it overlays the ROM mirrors.
  if (!sram_.empty()) {
    if (map_ == Map::LoRom && b >= 0x70 && b <= 0x7D && a < 0x8000) {
      value = sram_[mirror((b & 0x0F) << 15 | a, u32(sram_.size()))];
      return true;
    }
    if (map_ != Map::LoRom && (bank & 0x60) == 0x20 && a >= 0x6000 && a < 0x8000) {
      value = sram_[mirror((b & 0x1F) << 13 | (a - 0x6000), u32(sram_.size()))];
      return true;
    }
  }
  bool ok;
  const u32 offset = rom_offset(addr, ok);
  if (!ok) return false;
  value = rom_[offset];
  return true;
}

bool Cartridge::write(u32 addr, u8 value) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF, b = bank & 0x7F;
  if (sram_.empty()) return false;
  if (map_ == Map::LoRom && b >= 0x70 && b <= 0x7D && a < 0x8000) {
    sram_[mirror((b & 0x0F) << 15 | a, u32(sram_.size()))] = value;
    return true;
  }
  if (map_ != Map::LoRom && (bank & 0x60) == 0x20 && a >= 0x6000 && a < 0x8000) {
    sram_[mirror((b & 0x1F) << 13 | (a - 0x6000), u32(sram_.size()))] = value;
    return true;
  }
  return false;
}

}  // namespace emu::snes
