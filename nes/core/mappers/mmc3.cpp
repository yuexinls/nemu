// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper 4: Nintendo MMC3 (TxROM boards), and mapper 118 (TxSROM, whose
// nametable mirroring comes from the CHR bank registers instead of $A000).
//
//   $8000 even  bank select: bits 0-2 register R0-R7, bit 6 PRG mode, bit 7 CHR mode (A12 inversion)
//   $8000 odd   bank data
//   $A000 even  mirroring (0 vertical, 1 horizontal)    $A001 odd  WRAM enable (bit 7) / write protect (bit 6)
//   $C000 even  IRQ latch     $C001 odd  IRQ reload
//   $E000 even  IRQ disable + acknowledge   $E001 odd  IRQ enable
//
// The IRQ counter has no connection to the CPU clock: it is clocked by rising
// edges of PPU address line A12, which during rendering happen once per
// scanline when sprites and background use different pattern tables. A rise
// only counts if A12 stayed low for several PPU dots first (the chip filters
// glitches), which is why the eight garbage sprite fetches on a scanline do
// not each count.
#include <array>
#include <utility>

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

class Mmc3 final : public Mapper {
 public:
  Mmc3(CartData& c, bool old_irq, bool txsrom) : Mapper(c), old_irq_(old_irq), txsrom_(txsrom) {
    wants_ppu_address_ = true;
    four_screen_ = c.header.mirroring == Mirroring::FourScreen;
    horizontal_ = c.header.mirroring != Mirroring::Vertical;
  }
  const char* name() const override { return txsrom_ ? "TxSROM" : "MMC3"; }

  Mirroring mirroring() const override {
    if (four_screen_) return Mirroring::FourScreen;
    return horizontal_ ? Mirroring::Horizontal : Mirroring::Vertical;
  }

  // TxSROM: bit 7 of the CHR register that covers a nametable's address picks its RAM page.
  unsigned nametable_page(unsigned table) const override {
    if (!txsrom_) return Mapper::nametable_page(table);
    return (chr_register(table) >> 7) & 1;
  }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      value = prg_read(prg_bank(addr), 0x2000, addr & 0x1FFF);
      return true;
    }
    if (addr >= 0x6000 && has_prg_ram() && ram_enabled_) {
      value = ram_read(addr - 0x6000u);
      return true;
    }
    return false;
  }

  void cpu_write(u16 addr, u8 value) override {
    const bool odd = (addr & 1) != 0;
    if (addr >= 0x6000 && addr < 0x8000) {
      if (has_prg_ram() && ram_enabled_ && !ram_protect_) ram_write(addr - 0x6000u, value);
      return;
    }
    if (addr < 0x8000) return;
    switch ((addr >> 13) & 3) {
      case 0:  // $8000-$9FFF
        if (!odd) bank_select_ = value;
        else regs_[bank_select_ & 7] = value;
        break;
      case 1:  // $A000-$BFFF
        if (!odd) horizontal_ = (value & 1) != 0;
        else {
          ram_enabled_ = (value & 0x80) != 0;
          ram_protect_ = (value & 0x40) != 0;
        }
        break;
      case 2:  // $C000-$DFFF
        if (!odd) irq_latch_ = value;
        else {
          irq_counter_ = 0;
          irq_reload_ = true;
        }
        break;
      default:  // $E000-$FFFF
        if (!odd) {
          irq_enabled_ = false;
          irq_ = false;
        } else {
          irq_enabled_ = true;
        }
        break;
    }
  }

  u8 ppu_read(u16 addr) override {
    const unsigned slot = (addr >> 10) & 7;
    return chr_read(chr_bank(slot), 0x400, addr & 0x3FF);
  }
  void ppu_write(u16 addr, u8 value) override {
    const unsigned slot = (addr >> 10) & 7;
    chr_write(chr_bank(slot), 0x400, addr & 0x3FF, value);
  }

  void ppu_address(u16 addr, u64 ppu_clock) override {
    if (addr & 0x1000) {                       // A12 high
      if (a12_low_ && ppu_clock - a12_fell_ > kMinLowDots) clock_irq_counter();
      a12_low_ = false;
    } else if (!a12_low_) {                    // A12 just fell
      a12_low_ = true;
      a12_fell_ = ppu_clock;
    }
  }

  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(regs_);
    ar.io(bank_select_);
    ar.io(horizontal_);
    ar.io(ram_enabled_);
    ar.io(ram_protect_);
    ar.io(irq_latch_);
    ar.io(irq_counter_);
    ar.io(irq_reload_);
    ar.io(irq_enabled_);
    ar.io(a12_low_);
    ar.io(a12_fell_);
  }

 private:
  // Dots A12 must have been low before a rising edge counts (about 3 CPU cycles).
  static constexpr u64 kMinLowDots = 9;

  void clock_irq_counter() {
    const u8 before = irq_counter_;
    // ($C001 also zeroes the counter, so `irq_reload_` is redundant here; the rev A test below needs it.)
    if (irq_counter_ == 0 || irq_reload_) irq_counter_ = irq_latch_;
    else --irq_counter_;
    if (old_irq_) {
      // Rev A: no IRQ when the counter is *reloaded* to zero.
      if ((before != 0 || irq_reload_) && irq_counter_ == 0 && irq_enabled_) irq_ = true;
    } else if (irq_counter_ == 0 && irq_enabled_) {
      irq_ = true;
    }
    irq_reload_ = false;
  }

  // Which bank register covers 1 KB CHR slot `slot` (0-7, in pattern-table address order)?
  u8 chr_register(unsigned slot) const {
    const bool inverted = (bank_select_ & 0x80) != 0;
    if (inverted) slot ^= 4;  // swap the two pattern tables' roles
    if (slot < 4) {
      // R0 and R1 are 2 KB banks: their low bit comes from the slot.
      const u8 r = regs_[slot >> 1];
      return static_cast<u8>((r & 0xFE) | (slot & 1) | (r & 0x80));
    }
    return regs_[2 + (slot - 4)];
  }
  size_t chr_bank(unsigned slot) const {
    const u8 r = chr_register(slot);
    return txsrom_ ? (r & 0x7F) : r;
  }

  size_t prg_bank(u16 addr) const {
    const size_t last = prg_banks(0x2000) - 1;
    const bool swap = (bank_select_ & 0x40) != 0;
    switch ((addr >> 13) & 3) {
      case 0: return swap ? last - 1 : (regs_[6] & 0x3F);
      case 1: return regs_[7] & 0x3F;
      case 2: return swap ? (regs_[6] & 0x3F) : last - 1;
      default: return last;
    }
  }

  bool old_irq_;
  bool txsrom_;
  bool four_screen_ = false;
  bool horizontal_ = true;
  std::array<u8, 8> regs_{0, 2, 4, 5, 6, 7, 0, 1};
  u8 bank_select_ = 0;
  bool ram_enabled_ = true;
  bool ram_protect_ = false;
  u8 irq_latch_ = 0;
  u8 irq_counter_ = 0;
  bool irq_reload_ = false;
  bool irq_enabled_ = false;
  bool a12_low_ = false;
  u64 a12_fell_ = 0;
};

}  // namespace

std::unique_ptr<Mapper> make_mmc3(CartData& cart, const MapperOptions& options, bool txsrom) {
  return std::make_unique<Mmc3>(cart, options.mmc3_old_irq, txsrom);
}

}  // namespace emu::nes
