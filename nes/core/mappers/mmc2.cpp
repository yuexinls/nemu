// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper 9 (MMC2, Punch-Out!!) and mapper 10 (MMC4, Fire Emblem).
//
// Both switch the two 4 KB CHR halves with a *latch* that the PPU itself flips
// by fetching particular tiles: reading tile $FD or $FE of a half selects which
// of that half's two bank registers is in effect. The fetch that flips the latch
// still uses the old bank.
//   $A000 PRG   $B000/$C000 CHR left (latch FD/FE)   $D000/$E000 CHR right (FD/FE)   $F000 mirroring
// MMC2 has 8 KB PRG switching with three fixed banks above it; MMC4 has 16 KB
// switching with the last 16 KB fixed, plus 8 KB of PRG RAM.
#include <array>
#include <utility>

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

class Mmc2 final : public Mapper {
 public:
  Mmc2(CartData& c, bool mmc4) : Mapper(c), mmc4_(mmc4) {}
  const char* name() const override { return mmc4_ ? "MMC4" : "MMC2"; }

  Mirroring mirroring() const override { return horizontal_ ? Mirroring::Horizontal : Mirroring::Vertical; }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      if (mmc4_) {
        const size_t bank = addr < 0xC000 ? (prg_ & 0x0F) : prg_banks(0x4000) - 1;
        value = prg_read(bank, 0x4000, addr & 0x3FFF);
      } else {
        const size_t last = prg_banks(0x2000) - 1;
        const unsigned slot = (addr >> 13) & 3;  // 0: switchable, 1-3: the last three banks
        const size_t bank = slot == 0 ? (prg_ & 0x0F) : last - (3 - slot);
        value = prg_read(bank, 0x2000, addr & 0x1FFF);
      }
      return true;
    }
    if (mmc4_ && addr >= 0x6000 && has_prg_ram()) {
      value = ram_read(addr - 0x6000u);
      return true;
    }
    return false;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x6000 && addr < 0x8000) {
      if (mmc4_ && has_prg_ram()) ram_write(addr - 0x6000u, value);
      return;
    }
    switch (addr >> 12) {
      case 0xA: prg_ = value & 0x0F; break;
      case 0xB: chr_[0] = value & 0x1F; break;
      case 0xC: chr_[1] = value & 0x1F; break;
      case 0xD: chr_[2] = value & 0x1F; break;
      case 0xE: chr_[3] = value & 0x1F; break;
      case 0xF: horizontal_ = (value & 1) != 0; break;
      default: break;
    }
  }

  u8 ppu_read(u16 addr) override {
    const unsigned half = (addr >> 12) & 1;
    const u8 data = chr_read(chr_[half * 2 + latch_[half]], 0x1000, addr & 0xFFF);
    update_latch(addr);  // takes effect for the *next* fetch
    return data;
  }
  u8 ppu_peek(u16 addr) override {
    const unsigned half = (addr >> 12) & 1;
    return chr_read(chr_[half * 2 + latch_[half]], 0x1000, addr & 0xFFF);
  }
  void ppu_write(u16 addr, u8 value) override {
    const unsigned half = (addr >> 12) & 1;
    chr_write(chr_[half * 2 + latch_[half]], 0x1000, addr & 0xFFF, value);
  }

  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(prg_);
    ar.io(chr_);
    ar.io(latch_);
    ar.io(horizontal_);
  }

 private:
  void update_latch(u16 addr) {
    // Left half: the MMC2 only reacts to the exact first row of tile $FD/$FE;
    // the MMC4 (and the MMC2's right half) to any row of them.
    if (addr < 0x1000) {
      if (mmc4_) {
        if ((addr & 0xFF8) == 0xFD8) latch_[0] = 0;
        else if ((addr & 0xFF8) == 0xFE8) latch_[0] = 1;
      } else {
        if (addr == 0x0FD8) latch_[0] = 0;
        else if (addr == 0x0FE8) latch_[0] = 1;
      }
    } else {
      if ((addr & 0xFF8) == 0xFD8) latch_[1] = 0;
      else if ((addr & 0xFF8) == 0xFE8) latch_[1] = 1;
    }
  }

  bool mmc4_;
  u8 prg_ = 0;
  std::array<u8, 4> chr_{0, 0, 0, 0};
  std::array<u8, 2> latch_{1, 1};  // power-on: both halves in the FE state
  bool horizontal_ = false;
};

}  // namespace

std::unique_ptr<Mapper> make_mmc2(CartData& cart, bool mmc4) { return std::make_unique<Mmc2>(cart, mmc4); }

}  // namespace emu::nes
