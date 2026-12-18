// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper 69: Sunsoft FME-7 (and the 5B, whose extra sound chip is not emulated).
//   $8000 command (0-F)   $A000 parameter
//   0-7  CHR 1 KB banks   8  $6000 bank (bit 6: RAM, bit 7: RAM enable)   9-B  PRG 8 KB banks at $8000/$A000/$C000
//   C  mirroring (0 V, 1 H, 2 single low, 3 single high)   D  IRQ control   E/F  IRQ counter low/high
// The IRQ counter counts down once per CPU cycle.
#include <array>
#include <utility>

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

class Fme7 final : public Mapper {
 public:
  explicit Fme7(CartData& c) : Mapper(c) { wants_cpu_cycles_ = true; }
  const char* name() const override { return "Sunsoft FME-7"; }

  Mirroring mirroring() const override {
    switch (mirror_ & 3) {
      case 0: return Mirroring::Vertical;
      case 1: return Mirroring::Horizontal;
      case 2: return Mirroring::SingleLow;
      default: return Mirroring::SingleHigh;
    }
  }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      const size_t last = prg_banks(0x2000) - 1;
      const unsigned slot = (addr >> 13) & 3;
      const size_t bank = slot == 3 ? last : (prg_[slot + 1] & 0x3F);
      value = prg_read(bank, 0x2000, addr & 0x1FFF);
      return true;
    }
    if (addr >= 0x6000) {
      if (prg_[0] & 0x40) {  // RAM selected
        if (!(prg_[0] & 0x80) || !has_prg_ram()) return false;  // disabled: open bus
        value = ram_read(addr - 0x6000u);
      } else {
        value = prg_read(prg_[0] & 0x3F, 0x2000, addr & 0x1FFF);
      }
      return true;
    }
    return false;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x6000 && addr < 0x8000) {
      if ((prg_[0] & 0xC0) == 0xC0 && has_prg_ram()) ram_write(addr - 0x6000u, value);
      return;
    }
    if (addr < 0x8000) return;
    switch ((addr >> 13) & 3) {
      case 0:
        command_ = value & 0x0F;
        break;
      case 1:
        parameter(value);
        break;
      default:
        break;  // $C000-$FFFF: Sunsoft 5B sound registers (not emulated)
    }
  }

  u8 ppu_read(u16 addr) override { return chr_read(chr_[(addr >> 10) & 7], 0x400, addr & 0x3FF); }
  void ppu_write(u16 addr, u8 value) override { chr_write(chr_[(addr >> 10) & 7], 0x400, addr & 0x3FF, value); }

  void cpu_cycle() override {
    if (!counter_enabled_) return;
    --counter_;
    if (counter_ == 0xFFFF && irq_enabled_) irq_ = true;
  }

  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(command_);
    ar.io(chr_);
    ar.io(prg_);
    ar.io(mirror_);
    ar.io(irq_enabled_);
    ar.io(counter_enabled_);
    ar.io(counter_);
  }

 private:
  void parameter(u8 value) {
    if (command_ < 8) {
      chr_[command_] = value;
    } else if (command_ < 0x0C) {
      prg_[command_ - 8] = value;
    } else if (command_ == 0x0C) {
      mirror_ = value & 3;
    } else if (command_ == 0x0D) {
      irq_enabled_ = (value & 1) != 0;
      counter_enabled_ = (value & 0x80) != 0;
      irq_ = false;  // writing the control register acknowledges the IRQ
    } else if (command_ == 0x0E) {
      counter_ = static_cast<u16>((counter_ & 0xFF00) | value);
    } else {
      counter_ = static_cast<u16>((counter_ & 0x00FF) | (value << 8));
    }
  }

  u8 command_ = 0;
  std::array<u8, 8> chr_{};
  std::array<u8, 4> prg_{};  // [0] = $6000 window, [1..3] = $8000/$A000/$C000
  u8 mirror_ = 0;
  bool irq_enabled_ = false;
  bool counter_enabled_ = false;
  u16 counter_ = 0;
};

}  // namespace

std::unique_ptr<Mapper> make_fme7(CartData& cart) { return std::make_unique<Fme7>(cart); }

}  // namespace emu::nes
