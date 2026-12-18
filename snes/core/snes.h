// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/archive.h"
#include "common/types.h"
#include "snes/core/apu.h"
#include "snes/core/cartridge.h"
#include "snes/core/cpu.h"
#include "snes/core/cx4.h"
#include "snes/core/gsu.h"
#include "snes/core/sa1.h"
#include "snes/core/obc1.h"
#include "snes/core/sdd1.h"
#include "snes/core/spc7110.h"
#include "snes/core/upd7725.h"
#include "snes/core/ppu.h"

namespace emu::snes {

// The SNES: the 5A22 (CPU), the PPUs, 128 KiB of work RAM and the cartridge,
// joined by the A bus (24-bit addresses) and the B bus ($2100-$21FF).
// The sound unit (Apu) runs on its own clock and is caught up to the CPU when
// the CPU touches its ports and at the end of every line; audio() is each
// frame's sound; the PPU draws each line as the CPU's timing finishes it.
class Snes {
 public:
  Snes() : cpu_(*this, ppu_) { ppu_.attach(cpu_); }

  // `region`: forced, else the cartridge's.
  bool load(std::vector<u8> rom, std::string& error, std::optional<Region> region = std::nullopt);
  void power();
  void reset();
  void run_frame();  // until the next frame starts (V wraps to 0)
  // The sound of the last run_frame(): left/right pairs at sample_rate() (32040 Hz).
  const std::vector<s16>& audio() { return apu_.dsp().output(); }
  static double sample_rate() { return Apu::kClockHz / 768; }

  // Cheats on what the CPU (and DMA) read: `address` reads `value` (with
  // compare >= 0, only while the byte there equals it). An address in a ROM
  // bank also covers its mirror $80 banks away (FastROM games run there).
  struct ReadPatch {
    u32 address = 0;
    u8 value = 0;
    int compare = -1;
  };
  void set_read_patches(std::vector<ReadPatch> patches) { patches_ = std::move(patches); }

  // The A bus (what a 24-bit address reaches) and the B bus ($21rr).
  u8 read_a(u32 addr, u8 open_bus) {
    const u8 v = read_a_bus(addr, open_bus);
    return patches_.empty() ? v : patched(addr, v);
  }
  void write_a(u32 addr, u8 data);
  u8 read_b(u8 reg, u8 open_bus);
  void write_b(u8 reg, u8 data);
  static bool is_wram(u32 addr) {
    const u32 bank = addr >> 16;
    return bank == 0x7E || bank == 0x7F || (!(bank & 0x40) && (addr & 0xFFFF) < 0x2000);
  }

  void line_end() {  // (from the CPU's timing, before V advances)
    ppu_.end_line(cpu_.vcounter());
    apu_.catch_up(cpu_.clock());
    if (gsu_) sync_gsu();
    if (nec_) sync_nec();
    if (sa1_) sync_sa1();
    if (cx4_) sync_cx4();
    if (spc7110_ && spc7110_->has_rtc()) spc7110_->advance(cpu_.clock(), region_ == Region::Pal);
  }

  Cpu& cpu() { return cpu_; }
  Apu& apu() { return apu_; }
  Ppu& ppu() { return ppu_; }
  Cartridge& cartridge() { return cart_; }
  Gsu* gsu() { return gsu_.get(); }  // (a Super FX cartridge's)
  Upd7725* dsp_chip() { return nec_.get(); }  // (a DSP-1..4 or ST010/ST011 cartridge's)
  Sa1* sa1() { return sa1_.get(); }  // (an SA-1 cartridge's)
  Cx4* cx4() { return cx4_.get(); }  // (a CX4 cartridge's)
  Obc1* obc1() { return obc1_.get(); }  // (an OBC-1 cartridge's)
  Sdd1* sdd1() { return sdd1_.get(); }  // (an S-DD1 cartridge's)
  Spc7110* spc7110() { return spc7110_.get(); }  // (an SPC7110 cartridge's)
  // The firmware for a DSP cartridge (its program and data ROMs), before load().
  // A chip's firmware, before load(): the DSP-1..4's program and data ROM, or the CX4's data ROM.
  void set_dsp_firmware(std::vector<u8> data) { dsp_firmware_ = std::move(data); }
  std::array<u8, 0x20000>& wram() { return wram_; }
  Region region() const { return region_; }

  void serialize(Archive& ar);

 private:
  u8 read_a_bus(u32 addr, u8 open_bus);
  // The Super FX board's map: GSU registers $3000-$34FF, RAM at $6000-$7FFF
  // (its first 8 KiB) and $70-$71, ROM LoROM in $00-$3F and linear in $40-$5F.
  u8 gsu_read(u32 addr, u8 open_bus);
  void gsu_write(u32 addr, u8 data);
  // Where a DSP's DR and SR are: banks, addresses, and the address bit that
  // picks SR (the boards differ: LoROM up to 1 MiB, LoROM 2 MiB, HiROM, DSP-4).
  struct NecMap {
    u8 bank_lo = 0, bank_hi = 0;
    u16 addr_lo = 0, addr_hi = 0, sr_bit = 0;
  };
  // (The ST010/ST011 boards: DR/SR at $60-$67:0000-3FFF, SR at odd
  // addresses; the data RAM at $68-$6F:0000-7FFF.)
  bool nec_ram_at(u32 addr) const {
    const u32 bank = (addr >> 16) & 0x7F;
    return nec_->is_upd96050() && bank >= 0x68 && bank <= 0x6F && (addr & 0x8000) == 0;
  }
  bool nec_at(u32 addr, bool& sr) const {
    const u32 bank = (addr >> 16) & 0x7F, a = addr & 0xFFFF;
    if (bank < nec_map_.bank_lo || bank > nec_map_.bank_hi || a < nec_map_.addr_lo || a > nec_map_.addr_hi) return false;
    sr = a & nec_map_.sr_bit;
    return true;
  }
  void sync_nec() { nec_->run_until(cpu_.clock(), Cpu::master_clock_hz(region_)); }
  void sync_cx4() {
    cx4_->run_until(cpu_.clock());
    cpu_.set_cart_irq(cx4_->irq());
  }
  void sync_gsu() {
    gsu_->run_until(cpu_.clock());
    cpu_.set_cart_irq(gsu_->irq());
  }
  void sync_sa1() {
    sa1_->run_until(cpu_.clock());
    cpu_.set_cart_irq(sa1_->snes_irq());
  }
  u8 patched(u32 addr, u8 v) const {
    for (const ReadPatch& p : patches_) {
      const u32 bank = p.address >> 16;
      const bool mirror = (bank & 0x7E) != 0x7E && addr == (p.address ^ 0x800000);
      if ((addr == p.address || mirror) && (p.compare < 0 || p.compare == v)) return p.value;
    }
    return v;
  }

  std::vector<ReadPatch> patches_;
  Cartridge cart_;
  std::unique_ptr<Gsu> gsu_;
  std::unique_ptr<Upd7725> nec_;
  std::unique_ptr<Sa1> sa1_;
  std::unique_ptr<Sdd1> sdd1_;
  std::unique_ptr<Obc1> obc1_;
  std::unique_ptr<Cx4> cx4_;
  std::unique_ptr<Spc7110> spc7110_;
  NecMap nec_map_;
  std::vector<u8> dsp_firmware_;
  Ppu ppu_;
  Cpu cpu_;
  Apu apu_;
  Region region_ = Region::Ntsc;
  std::array<u8, 0x20000> wram_{};
  u32 wram_addr_ = 0;  // WMADD, 17 bits
};

}  // namespace emu::snes
