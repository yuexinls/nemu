// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <vector>

#include "common/archive.h"
#include "common/types.h"
#include "snes/core/w65816.h"

namespace emu::snes {

// The SA-1: a second 65C816 in the cartridge at 10.74 MHz (half the master
// clock), with 2 KiB of its own fast RAM (I-RAM), the battery RAM (BW-RAM,
// shared with the SNES and also seen by the SA-1 as a 2- or 4-bit-per-pixel
// bitmap), the Super MMC (four 1 MiB ROM windows), a multiplier/divider/
// accumulator, a variable-length bit reader, a timer, DMA, and character
// conversion (a bitmap in BW-RAM turned into SNES tiles, for the SNES's DMA
// or written pixel row by pixel row).
//
// It runs behind the SNES CPU and catches up (run_until) when the SNES
// touches its registers, I-RAM or BW-RAM, and at the end of every line.
// Timing: ROM, I-RAM, registers and internal cycles 2 master clocks, BW-RAM
// 4; the waits when both CPUs want ROM or BW-RAM at once are not modelled,
// and the arithmetic unit's result is ready at once. BW-RAM write protection
// ($2226-$2228) is not applied, as in bsnes; I-RAM's ($2229-$222A) is.
//
// References: fullsnes (registers, maps), bsnes (behaviour of the details).
// Nukora's own code.
class Sa1 final : public W65816::Bus {
 public:
  Sa1(const std::vector<u8>& rom, std::vector<u8>& bwram) : rom_(rom), bwram_(bwram), core_(*this) {}

  void power(bool pal);
  void reset();

  // The SNES's side of the cartridge (banks $00-$3F/$80-$BF from $2200,
  // $40-$4F and $C0-$FF; the Snes routes everything else). False: nothing
  // here (open bus).
  bool snes_read(u32 addr, u8& value);
  void snes_write(u32 addr, u8 data);
  // A SNES read that needs the SA-1 caught up first (registers, I-RAM,
  // BW-RAM, the vectors it can replace); ROM reads need not.
  static bool shared(u32 addr) {
    const u32 bank = (addr >> 16) & 0xFF, a = addr & 0xFFFF;
    if ((bank & 0xF0) == 0x40) return true;
    if (bank & 0x40) return false;
    return (a >= 0x2200 && a < 0x2400) || (a >= 0x3000 && a < 0x3800) || (a >= 0x6000 && a < 0x8000) ||
           (bank == 0 && a >= 0xFFE0);
  }

  bool snes_irq() const {  // the cartridge's IRQ line to the SNES
    return (s_.cpu_irqfl && s_.cpu_irqen) || (s_.chdma_irqfl && s_.chdma_irqen);
  }

  void run_until(u64 master);
  u64 clock() const { return clock_; }

  W65816& core() { return core_; }
  std::array<u8, 0x800>& iram() { return iram_; }
  bool running() const { return !s_.resb && !s_.rdyb; }

  // W65816::Bus (the SA-1 CPU's accesses)
  u8 read(u32 addr, W65816::Cycle kind) override;
  void write(u32 addr, u8 value) override;
  void idle() override { tick(2); }

  void serialize(Archive& ar);

 private:
  void tick(int clocks);
  u8 rom_read(u32 addr) const;  // through the Super MMC
  u8 io_read(u16 addr, bool sa1_side);
  void io_write(u16 addr, u8 data);
  void update_irqs();
  // BW-RAM: by offset; as a bitmap (one pixel per address).
  u8 bw_read(u32 offset) const { return bwram_.empty() ? 0 : bwram_[offset % bwram_.size()]; }
  void bw_write(u32 offset, u8 v) {
    if (!bwram_.empty()) bwram_[offset % bwram_.size()] = v;
  }
  u8 bitmap_read(u32 pixel) const;
  void bitmap_write(u32 pixel, u8 v);
  bool iram_writable(u16 a, bool sa1_side) const {
    return ((sa1_side ? s_.ciwp : s_.siwp) >> ((a >> 8) & 7)) & 1;
  }
  void dma_normal();
  u8 dma_cc1_read(u32 offset);
  void dma_cc2();

  const std::vector<u8>& rom_;
  std::vector<u8>& bwram_;
  W65816 core_;
  std::array<u8, 0x800> iram_{};
  u64 clock_ = 0;
  u8 mdr_ = 0;  // the SA-1 bus's last value (open bus)

  struct State {
    // $2200 CCNT (SNES): the SA-1 held in reset / waiting; messages each way.
    bool resb = true, rdyb = false;
    bool start = false;  // out of reset: begin at CRV
    u8 smeg = 0, cmeg = 0;
    // Interrupts to the SA-1 (flags, enables) and to the SNES.
    bool sa1_irqfl = false, timer_irqfl = false, dma_irqfl = false, sa1_nmifl = false;
    bool sa1_irqen = false, timer_irqen = false, dma_irqen = false, sa1_nmien = false;
    bool cpu_irqfl = false, chdma_irqfl = false, cpu_irqen = false, chdma_irqen = false;
    bool cpu_ivsw = false, cpu_nvsw = false;  // the SNES's IRQ/NMI vectors replaced
    u8 pad0 = 0;  // (explicit gaps: no padding in a save state, see Archive::io)
    u16 crv = 0, cnv = 0, civ = 0;            // the SA-1's reset, NMI, IRQ vectors
    u16 snv = 0, siv = 0;                     // the SNES's replacements
    // The timer.
    bool hvselb = false, ven = false, hen = false;
    u8 pad1 = 0;
    u16 hcnt = 0, vcnt = 0;
    u8 pad2[2] = {};
    u32 hcounter = 0, vcounter = 0;  // (hcounter in master clocks)
    u16 hcr = 0, vcr = 0;            // latched by reading $2302
    // The Super MMC: banks C, D, E, F (bit 7: projected onto $00-$3F/$80-$BF too).
    u8 mmc[4] = {0, 1, 2, 3};
    bool mmc_mode[4] = {false, false, false, false};
    u8 sbm = 0, bmap = 0;  // BW-RAM blocks at $6000 (SNES, SA-1; SA-1 bit 7: the bitmap)
    u8 siwp = 0, ciwp = 0;
    bool bbf = false;      // the bitmap: 2 bits per pixel (else 4)
    // DMA and character conversion.
    bool dmaen = false, dprio = false, cden = false, cdsel = false, dd = false;
    u8 sd = 0;
    u8 dmasize = 0, dmacb = 0;
    u8 pad3[3] = {};
    u32 dsa = 0, dda = 0;
    u16 dtc = 0;
    bool cc1_active = false;  // the SNES's DMA reads BW-RAM through type 1 conversion
    u8 cc2_line = 0;
    u8 brf[16] = {};
    // Arithmetic.
    bool md = false, acm = false, overflow = false;
    u8 pad4 = 0;
    u16 ma = 0, mb = 0;
    u64 mr = 0;
    // Variable-length bits.
    bool hl = false;
    u8 vb = 16, vbit = 0;
    u8 pad5 = 0;
    u32 va = 0;
  } s_;
  bool pal_ = false;
};

}  // namespace emu::snes
