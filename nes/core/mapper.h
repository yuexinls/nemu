// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <memory>
#include <string>

#include "common/archive.h"
#include "nes/core/cartridge.h"

namespace emu::nes {

// Behaviour switches for mappers that exist in more than one hardware revision.
struct MapperOptions {
  // MMC3: the original (rev A) counts IRQs differently from later revisions
  // (blargg's mmc3_test 5-MMC3 vs 6-MMC3_alt). Most games work on both.
  bool mmc3_old_irq = false;
};

// Cartridge-side logic: bank switching, cartridge RAM, mirroring control, and
// IRQ sources such as the MMC3 scanline counter.
class Mapper {
 public:
  explicit Mapper(CartData& cart) : cart_(cart) {}
  virtual ~Mapper() = default;

  virtual const char* name() const = 0;
  virtual void reset() {}

  // CPU bus, $4020-$FFFF. Returns true if the cartridge drives the bus; if
  // false the bus keeps its open-bus value. `cpu_peek` must be free of side
  // effects (it serves the debugger and trace logger).
  virtual bool cpu_peek(u16 addr, u8& value) const = 0;
  virtual bool cpu_read(u16 addr, u8& value) { return cpu_peek(addr, value); }
  virtual void cpu_write(u16 addr, u8 value) = 0;

  // PPU pattern-table space, $0000-$1FFF. Nametables are the PPU's job; it asks
  // nametable_page() which of the console's two 1 KB RAM pages (or, for
  // four-screen boards, four) a nametable maps to.
  virtual u8 ppu_read(u16 addr) = 0;
  // A pattern read without side effects (MMC2/MMC4 latches): for drawing
  // extras that the hardware never fetches (the "no sprite limit" option).
  virtual u8 ppu_peek(u16 addr) { return ppu_read(addr); }
  virtual void ppu_write(u16 addr, u8 value) = 0;
  virtual Mirroring mirroring() const { return cart_.header.mirroring; }
  virtual unsigned nametable_page(unsigned table) const;

  // --- optional services; the Bus and PPU only call these when asked for ---
  // Called every CPU cycle if wants_cpu_cycles() (cycle-counting IRQs).
  virtual void cpu_cycle() {}
  // Called for every access on the PPU's external address bus below $3F00
  // (pattern fetches, nametable fetches, $2006 updates) if wants_ppu_address().
  // `ppu_clock` counts PPU dots since power-on. MMC3 derives its scanline
  // counter from rising edges of address line A12.
  virtual void ppu_address(u16 addr, u64 ppu_clock) { (void)addr, (void)ppu_clock; }

  bool irq_line() const { return irq_; }
  bool wants_cpu_cycles() const { return wants_cpu_cycles_; }
  bool wants_ppu_address() const { return wants_ppu_address_; }
  void attach_clock(const u64* cpu_cycles) { cpu_clock_ = cpu_cycles; }

  // Saves cartridge RAM by default; mappers with registers extend it.
  virtual void serialize(Archive& ar);

 protected:
  // ---- banking helpers: every index wraps around the memory size, so a
  // board that has fewer banks than its registers can address just repeats ----
  u8 prg_read(size_t bank, size_t bank_size, unsigned offset) const {
    return cart_.prg_rom[(bank * bank_size + offset) % cart_.prg_rom.size()];
  }
  size_t prg_banks(size_t bank_size) const {
    const size_t n = cart_.prg_rom.size() / bank_size;
    return n ? n : 1;
  }
  bool chr_is_ram() const { return cart_.chr_rom.empty(); }
  u8 chr_read(size_t bank, size_t bank_size, unsigned offset) const {
    const auto& m = chr_is_ram() ? cart_.chr_ram : cart_.chr_rom;
    return m.empty() ? 0 : m[(bank * bank_size + offset) % m.size()];
  }
  void chr_write(size_t bank, size_t bank_size, unsigned offset, u8 value) {
    if (chr_is_ram() && !cart_.chr_ram.empty())
      cart_.chr_ram[(bank * bank_size + offset) % cart_.chr_ram.size()] = value;
  }
  size_t chr_banks(size_t bank_size) const {
    const size_t total = chr_is_ram() ? cart_.chr_ram.size() : cart_.chr_rom.size();
    const size_t n = total / bank_size;
    return n ? n : 1;
  }
  bool has_prg_ram() const { return !cart_.prg_ram.empty(); }
  u8 ram_read(size_t offset) const { return cart_.prg_ram[offset % cart_.prg_ram.size()]; }
  void ram_write(size_t offset, u8 value) { cart_.prg_ram[offset % cart_.prg_ram.size()] = value; }
  u64 cpu_cycles() const { return cpu_clock_ ? *cpu_clock_ : 0; }
  // Boards with no RAM logic of their own: $6000-$7FFF is plain RAM if the header
  // gives the cartridge any (iNES 1.0 images always get 8 KB; NES 2.0 says exactly),
  // otherwise open bus.
  bool plain_ram_peek(u16 addr, u8& value) const {
    if (addr < 0x6000 || addr >= 0x8000 || !has_prg_ram()) return false;
    value = ram_read(addr - 0x6000u);
    return true;
  }
  void plain_ram_write(u16 addr, u8 value) {
    if (addr >= 0x6000 && addr < 0x8000 && has_prg_ram()) ram_write(addr - 0x6000u, value);
  }

  CartData& cart_;
  bool irq_ = false;
  bool wants_cpu_cycles_ = false;
  bool wants_ppu_address_ = false;

 private:
  const u64* cpu_clock_ = nullptr;
};

std::unique_ptr<Mapper> create_mapper(CartData& cart, const MapperOptions& options, std::string& error);

}  // namespace emu::nes
