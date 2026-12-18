// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper 1: Nintendo MMC1 (SxROM boards). Five-bit serial registers.
//
// Registers (selected by address bits 14-13 of the completing write):
//   $8000 control  : bits 0-1 mirroring (0/1 single-screen low/high, 2 vertical, 3 horizontal)
//                    bits 2-3 PRG mode (0,1: 32 KB; 2: first bank fixed, 16 KB switch at $C000;
//                                       3: last bank fixed, 16 KB switch at $8000)
//                    bit 4    CHR mode (0: one 8 KB bank, 1: two 4 KB banks)
//   $A000 CHR 0, $C000 CHR 1, $E000 PRG (bits 0-3 bank, bit 4 = WRAM disable)
// Larger boards reuse CHR register bits: SUROM (512 KB PRG) takes PRG A18 from
// CHR 0 bit 4; SXROM (32 KB WRAM) takes the WRAM bank from CHR 0 bits 2-3.
#include <array>
#include <utility>

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

class Mmc1 final : public Mapper {
 public:
  explicit Mmc1(CartData& c) : Mapper(c) {}
  const char* name() const override { return "MMC1"; }

  void reset() override {
    // A reset leaves the registers alone except for the control register's PRG mode.
    shift_ = kShiftEmpty;
    control_ |= 0x0C;
  }

  Mirroring mirroring() const override {
    switch (control_ & 3) {
      case 0: return Mirroring::SingleLow;
      case 1: return Mirroring::SingleHigh;
      case 2: return Mirroring::Vertical;
      default: return Mirroring::Horizontal;
    }
  }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      value = prg_read(prg_bank(addr), 0x4000, addr & 0x3FFF);
      return true;
    }
    if (addr >= 0x6000 && has_prg_ram() && wram_enabled()) {
      value = ram_read(wram_offset() + (addr - 0x6000u));
      return true;
    }
    return false;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x6000 && addr < 0x8000) {
      if (has_prg_ram() && wram_enabled()) ram_write(wram_offset() + (addr - 0x6000u), value);
      return;
    }
    if (addr < 0x8000) return;

    // A read-modify-write instruction writes twice on consecutive cycles; the
    // chip only notices the first.
    const u64 now = cpu_cycles();
    if (now - last_write_ < 2) {
      last_write_ = now;
      return;
    }
    last_write_ = now;

    if (value & 0x80) {  // reset the shift register and force PRG mode 3
      shift_ = kShiftEmpty;
      control_ |= 0x0C;
      return;
    }
    const bool complete = (shift_ & 1) != 0;  // the marker bit reached the bottom: this is the 5th write
    shift_ = static_cast<u8>((shift_ >> 1) | ((value & 1) << 4));
    if (!complete) return;
    const u8 data = shift_;
    shift_ = kShiftEmpty;
    switch ((addr >> 13) & 3) {
      case 0: control_ = data; break;
      case 1: chr_[0] = data; break;
      case 2: chr_[1] = data; break;
      default: prg_ = data; break;
    }
  }

  u8 ppu_read(u16 addr) override {
    const auto [bank, size] = chr_bank(addr);
    return chr_read(bank, size, addr % size);
  }
  void ppu_write(u16 addr, u8 value) override {
    const auto [bank, size] = chr_bank(addr);
    chr_write(bank, size, addr % size, value);
  }

  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(shift_);
    ar.io(control_);
    ar.io(chr_);
    ar.io(prg_);
    ar.io(last_write_);
  }

 private:
  static constexpr u8 kShiftEmpty = 0x10;

  // 512 KB boards (SUROM/SXROM) split PRG into two 256 KB halves chosen by CHR 0 bit 4.
  size_t prg_window() const { return prg_banks(0x4000) > 16 ? 16 : prg_banks(0x4000); }
  size_t prg_outer() const { return prg_banks(0x4000) > 16 ? ((chr_[0] >> 4) & 1) * 16u : 0u; }

  size_t prg_bank(u16 addr) const {
    const size_t window = prg_window();
    const bool high = addr >= 0xC000;
    size_t local;
    switch ((control_ >> 2) & 3) {
      case 2: local = high ? (prg_ & 0x0F) : 0; break;               // first bank fixed
      case 3: local = high ? window - 1 : (prg_ & 0x0F); break;       // last bank fixed
      default: local = (prg_ & 0x0E) + (high ? 1 : 0); break;         // 32 KB: low bit ignored
    }
    return prg_outer() + local % window;
  }

  // Returns (bank number, bank size in bytes) for a pattern-table address.
  std::pair<size_t, size_t> chr_bank(u16 addr) const {
    if (control_ & 0x10) return {chr_[addr >= 0x1000 ? 1 : 0] & 0x1F, 0x1000};  // two 4 KB banks
    return {(chr_[0] & 0x1E) >> 1, 0x2000};                                    // one 8 KB bank
  }

  bool wram_enabled() const { return (prg_ & 0x10) == 0; }
  size_t wram_offset() const {
    // SXROM: CHR 0 bits 2-3 pick one of four 8 KB WRAM banks.
    return cart_.prg_ram.size() > 0x2000 ? ((chr_[0] >> 2) & 3) * 0x2000u : 0u;
  }

  u8 shift_ = kShiftEmpty;
  u8 control_ = 0x0C;
  std::array<u8, 2> chr_{0, 0};
  u8 prg_ = 0;
  u64 last_write_ = ~u64{0} - 8;  // "long ago"
};

}  // namespace

std::unique_ptr<Mapper> make_mmc1(CartData& cart) { return std::make_unique<Mmc1>(cart); }

}  // namespace emu::nes
