// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The "one register" boards: a single write anywhere in $8000-$FFFF (or a few
// registers in one corner of the map) switches PRG and/or CHR. Nothing here
// has IRQs or sub-cycle behaviour.
//
//   2    UxROM    16 KB PRG switch at $8000, last bank fixed at $C000, CHR RAM
//   3    CNROM    8 KB CHR switch
//   7    AxROM    32 KB PRG switch + single-screen mirroring select
//   11   Color Dreams  32 KB PRG (bits 0-1) + 8 KB CHR (bits 4-7)
//   34   BNROM / NINA-001   32 KB PRG switch (BNROM) or 4 KB CHR + PRG regs at $7FFD-$7FFF (NINA-001)
//   66   GxROM    32 KB PRG (bits 4-5) + 8 KB CHR (bits 0-1)
//   78   Irem 74161/32 (Holy Diver / Cosmo Carrier)
//   180  UxROM with the fixed and switchable halves swapped (Crazy Climber)
//   28   Action 53: a multicart mapper (outer/inner PRG banks, 32 KB CHR RAM, mirroring modes)
#include <array>
#include <utility>

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

// Shared skeleton: PRG read hook + register write hook; CHR is 8 KB banked.
class SimpleBase : public Mapper {
 public:
  using Mapper::Mapper;

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr < 0x8000) return plain_ram_peek(addr, value);
    value = prg(addr);
    return true;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr < 0x8000) return plain_ram_write(addr, value);
    // Boards without a latch that isolates the data bus see the written value
    // ANDed with the ROM byte at the same address (NES 2.0 submapper 2).
    if (bus_conflicts_) value &= prg(addr);
    write_register(addr, value);
  }

  u8 ppu_read(u16 addr) override { return chr_read(chr_bank(), 0x2000, addr); }
  void ppu_write(u16 addr, u8 value) override { chr_write(chr_bank(), 0x2000, addr, value); }

 protected:
  virtual u8 prg(u16 addr) const = 0;
  virtual void write_register(u16 addr, u8 value) = 0;
  virtual size_t chr_bank() const { return 0; }
  bool bus_conflicts_ = false;
};

class Uxrom final : public SimpleBase {
 public:
  Uxrom(CartData& c, bool fixed_high) : SimpleBase(c), fixed_high_(fixed_high) {
    bus_conflicts_ = c.header.submapper == 2;
  }
  const char* name() const override { return fixed_high_ ? "UxROM" : "UNROM (180)"; }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(bank_);
  }

 protected:
  u8 prg(u16 addr) const override {
    const bool low_half = addr < 0xC000;
    const size_t last = prg_banks(0x4000) - 1;
    // UxROM: $8000 switchable, $C000 fixed to the last bank. Mapper 180: the reverse.
    const size_t bank = fixed_high_ ? (low_half ? bank_ : last) : (low_half ? 0 : bank_);
    return prg_read(bank, 0x4000, addr & 0x3FFF);
  }
  void write_register(u16, u8 value) override { bank_ = value; }

 private:
  bool fixed_high_;
  u8 bank_ = 0;
};

class Cnrom final : public SimpleBase {
 public:
  explicit Cnrom(CartData& c) : SimpleBase(c) { bus_conflicts_ = c.header.submapper == 2; }
  const char* name() const override { return "CNROM"; }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(chr_);
  }

 protected:
  u8 prg(u16 addr) const override { return prg_read(0, 0x8000, addr & 0x7FFF); }  // 16 KB images repeat
  void write_register(u16, u8 value) override { chr_ = value; }
  size_t chr_bank() const override { return chr_; }

 private:
  u8 chr_ = 0;
};

class Axrom final : public SimpleBase {
 public:
  explicit Axrom(CartData& c) : SimpleBase(c) { bus_conflicts_ = c.header.submapper == 2; }
  const char* name() const override { return "AxROM"; }
  Mirroring mirroring() const override { return screen_ ? Mirroring::SingleHigh : Mirroring::SingleLow; }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(bank_);
    ar.io(screen_);
  }

 protected:
  u8 prg(u16 addr) const override { return prg_read(bank_, 0x8000, addr & 0x7FFF); }
  void write_register(u16, u8 value) override {
    bank_ = value & 0x07;
    screen_ = (value & 0x10) != 0;
  }

 private:
  u8 bank_ = 0;
  bool screen_ = false;
};

class ColorDreams final : public SimpleBase {
 public:
  explicit ColorDreams(CartData& c) : SimpleBase(c) { bus_conflicts_ = c.header.submapper == 2; }
  const char* name() const override { return "Color Dreams"; }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(reg_);
  }

 protected:
  u8 prg(u16 addr) const override { return prg_read(reg_ & 0x03, 0x8000, addr & 0x7FFF); }
  void write_register(u16, u8 value) override { reg_ = value; }
  size_t chr_bank() const override { return reg_ >> 4; }

 private:
  u8 reg_ = 0;
};

class Gxrom final : public SimpleBase {
 public:
  explicit Gxrom(CartData& c) : SimpleBase(c) { bus_conflicts_ = c.header.submapper == 2; }
  const char* name() const override { return "GxROM"; }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(reg_);
  }

 protected:
  u8 prg(u16 addr) const override { return prg_read((reg_ >> 4) & 0x03, 0x8000, addr & 0x7FFF); }
  void write_register(u16, u8 value) override { reg_ = value; }
  size_t chr_bank() const override { return reg_ & 0x03; }

 private:
  u8 reg_ = 0;
};

// Mapper 34 is two unrelated boards that share a number. BNROM has CHR RAM and
// switches 32 KB of PRG with any write to $8000+. NINA-001 has CHR ROM, PRG RAM
// at $6000-$7FFC, and its registers at $7FFD-$7FFF.
class Bnrom final : public Mapper {
 public:
  explicit Bnrom(CartData& c) : Mapper(c) {
    const u8 sub = c.header.submapper;
    nina_ = sub == 1 || (sub == 0 && !c.chr_rom.empty());
  }
  const char* name() const override { return nina_ ? "NINA-001" : "BNROM"; }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr >= 0x8000) {
      value = prg_read(prg_, 0x8000, addr & 0x7FFF);
      return true;
    }
    return plain_ram_peek(addr, value);  // NINA-001's RAM, or BNROM with RAM in its header
  }
  void cpu_write(u16 addr, u8 value) override {
    if (nina_) {
      if (addr == 0x7FFD) prg_ = value;
      else if (addr == 0x7FFE) chr_[0] = value;
      else if (addr == 0x7FFF) chr_[1] = value;
      else if (addr >= 0x6000 && addr < 0x8000 && has_prg_ram()) ram_write(addr - 0x6000u, value);
    } else if (addr >= 0x8000) {
      prg_ = value;
    } else {
      plain_ram_write(addr, value);
    }
  }
  u8 ppu_read(u16 addr) override {
    if (nina_) return chr_read(chr_[addr >> 12], 0x1000, addr & 0xFFF);
    return chr_read(0, 0x2000, addr);
  }
  void ppu_write(u16 addr, u8 value) override {
    if (nina_) chr_write(chr_[addr >> 12], 0x1000, addr & 0xFFF, value);
    else chr_write(0, 0x2000, addr, value);
  }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(prg_);
    ar.io(chr_);
  }

 private:
  bool nina_ = false;
  u8 prg_ = 0;
  std::array<u8, 2> chr_{0, 1};
};

class Irem78 final : public Mapper {
 public:
  explicit Irem78(CartData& c) : Mapper(c), sub_(c.header.submapper ? c.header.submapper : 3) {}
  const char* name() const override { return "Irem 74161/32"; }
  Mirroring mirroring() const override {
    if (sub_ == 1) return (reg_ & 0x08) ? Mirroring::SingleHigh : Mirroring::SingleLow;  // Cosmo Carrier
    return (reg_ & 0x08) ? Mirroring::Vertical : Mirroring::Horizontal;                    // Holy Diver
  }
  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr < 0x8000) return plain_ram_peek(addr, value);
    const size_t bank = addr < 0xC000 ? (reg_ & 0x07) : prg_banks(0x4000) - 1;
    value = prg_read(bank, 0x4000, addr & 0x3FFF);
    return true;
  }
  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x8000) reg_ = value;
    else plain_ram_write(addr, value);
  }
  u8 ppu_read(u16 addr) override { return chr_read(reg_ >> 4, 0x2000, addr); }
  void ppu_write(u16 addr, u8 value) override { chr_write(reg_ >> 4, 0x2000, addr, value); }
  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(reg_);
  }

 private:
  u8 sub_;
  u8 reg_ = 0;
};

// Mapper 28 (Action 53). A register number is written to $5000-$5FFF and its
// value to $8000-$FFFF:
//   $00 CHR RAM bank (bits 0-1)    $01 inner PRG bank (bits 0-3)
//   $80 mode: bits 0-1 mirroring (0/1 single-screen, 2 vertical, 3 horizontal),
//             bits 2-3 PRG mode (0,1: 32 KB; 2: $8000 fixed, switch $C000; 3: $C000 fixed, switch $8000),
//             bits 4-5 game size (32/64/128/256 KB): how many inner-bank bits take part
//   $81 outer PRG bank (in 32 KB units)
// In the single-screen mirroring modes the mode register's bit 0 picks the
// screen, and bit 4 of a value written to register $00 or $01 updates that bit,
// so a game can flip screens with a CHR or PRG bank write.
class Action53 final : public Mapper {
 public:
  explicit Action53(CartData& c) : Mapper(c) {}
  const char* name() const override { return "Action 53"; }

  Mirroring mirroring() const override {
    switch (mode_ & 3) {
      case 0: case 1: return (mode_ & 1) ? Mirroring::SingleHigh : Mirroring::SingleLow;
      case 2: return Mirroring::Vertical;
      default: return Mirroring::Horizontal;
    }
  }

  bool cpu_peek(u16 addr, u8& value) const override {
    if (addr < 0x8000) return plain_ram_peek(addr, value);
    unsigned lo, hi;
    banks(lo, hi);
    value = prg_read(addr < 0xC000 ? lo : hi, 0x4000, addr & 0x3FFF);
    return true;
  }

  void cpu_write(u16 addr, u8 value) override {
    if (addr >= 0x5000 && addr < 0x6000) {
      select_ = value & 0x81;
      return;
    }
    if (addr < 0x8000) return plain_ram_write(addr, value);
    switch (select_) {
      case 0x00:
        chr_ = value & 3;
        update_screen(value);
        break;
      case 0x01:
        inner_ = value & 0x0F;
        update_screen(value);
        break;
      case 0x80: mode_ = value; break;
      default: outer_ = value; break;
    }
  }

  u8 ppu_read(u16 addr) override { return chr_read(chr_, 0x2000, addr); }
  void ppu_write(u16 addr, u8 value) override { chr_write(chr_, 0x2000, addr, value); }

  void serialize(Archive& ar) override {
    Mapper::serialize(ar);
    ar.io(select_);
    ar.io(chr_);
    ar.io(inner_);
    ar.io(mode_);
    ar.io(outer_);
  }

 private:
  void update_screen(u8 value) {
    if (!(mode_ & 2)) mode_ = static_cast<u8>((mode_ & ~1) | ((value >> 4) & 1));
  }

  // 16 KB bank numbers for $8000 and $C000.
  void banks(unsigned& lo, unsigned& hi) const {
    const unsigned outb = static_cast<unsigned>(outer_) << 1;
    const unsigned size = (mode_ >> 4) & 3;
    const unsigned mask16 = (2u << size) - 1;      // inner bits that take part in 16 KB modes: 1,3,7,15
    switch ((mode_ >> 2) & 3) {
      case 0:
      case 1: {  // 32 KB: inner selects among the 32 KB blocks inside the game window
        const unsigned mask32 = (2u << size) - 2;  // 0,2,6,14
        lo = (outb & ~mask32) | ((inner_ << 1) & mask32);
        hi = lo | 1;
        break;
      }
      case 2:  // bottom fixed: $8000 = start of the outer bank, $C000 switches
        lo = outb;
        hi = (outb & ~mask16) | (inner_ & mask16);
        break;
      default:  // top fixed: $C000 = second half of the outer bank, $8000 switches
        lo = (outb & ~mask16) | (inner_ & mask16);
        hi = outb | 1;
        break;
    }
  }

  u8 select_ = 0;
  u8 chr_ = 0;
  u8 inner_ = 0;
  u8 mode_ = 0x3C;  // power-on: top-fixed 16 KB mode in the largest window ...
  u8 outer_ = 0xFF;  // ... on the last outer bank, so the reset vector is reachable
};

}  // namespace

std::unique_ptr<Mapper> make_simple_mapper(CartData& cart, std::string& error) {
  switch (cart.header.mapper) {
    case 2: return std::make_unique<Uxrom>(cart, /*fixed_high=*/true);
    case 180: return std::make_unique<Uxrom>(cart, /*fixed_high=*/false);
    case 3: return std::make_unique<Cnrom>(cart);
    case 7: return std::make_unique<Axrom>(cart);
    case 11: return std::make_unique<ColorDreams>(cart);
    case 34: return std::make_unique<Bnrom>(cart);
    case 66: return std::make_unique<Gxrom>(cart);
    case 78: return std::make_unique<Irem78>(cart);
    case 28: return std::make_unique<Action53>(cart);
    default:
      error = "internal error: not a simple mapper";
      return nullptr;
  }
}

}  // namespace emu::nes
