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

namespace emu::snes {

// The Super FX (GSU-1/GSU-2, also the MARIO chip): a 16-bit RISC CPU in the
// cartridge, with 16 registers, a one-byte instruction pipeline (so the byte
// after a jump or branch runs before the target: the "delay slot"), a 512-byte
// instruction cache, a ROM read buffer, and PLOT, which writes pixels straight
// into SNES tile format in the game pak RAM.
//
// It runs behind the SNES CPU and catches up (run_until) whenever the CPU
// touches the cartridge's registers, RAM or, while the GSU runs, ROM, and at
// the end of every line. Clock: the master clock (21.48 MHz) when CLSR is 1,
// half of it otherwise; costs per access as bsnes measures them (cache 1 / 2,
// ROM and RAM 5 / 6 master clocks).
//
// References: fullsnes (registers, opcodes, PLOT formats), bsnes' timing.
// Nukora's own code.
class Gsu {
 public:
  Gsu(const std::vector<u8>& rom, std::vector<u8>& ram) : rom_(rom), ram_(ram) {}

  void power();
  void reset() { power(); }

  // The SNES's side: $3000-$34FF (registers and the cache).
  u8 read_io(u16 addr, u8 open_bus);
  void write_io(u16 addr, u8 data);
  // The SNES's view of ROM and RAM while the GSU has them (RON / RAN with GO):
  // ROM reads give a fixed pattern (so interrupt vectors land in WRAM), RAM
  // reads open bus and writes nothing.
  bool owns_rom() const { return go() && (scmr_ & 0x10); }
  bool owns_ram() const { return go() && (scmr_ & 0x08); }
  static u8 rom_pattern(u32 addr) {
    static constexpr u8 kPattern[16] = {0x00, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x01,
                                        0x00, 0x01, 0x08, 0x01, 0x00, 0x01, 0x0C, 0x01};
    return kPattern[addr & 15];
  }

  bool go() const { return sfr_ & kG; }
  bool irq() const { return (sfr_ & kIrq) && !(cfgr_ & 0x80); }  // (the line to the SNES CPU)

  // Runs the GSU until its clock reaches `master` (in SNES master clocks).
  void run_until(u64 master);
  u64 clock() const { return clock_; }

  void serialize(Archive& ar);

  // (Tests.)
  u16 reg(int n) const { return r_[static_cast<size_t>(n)]; }
  u16 sfr() const { return sfr_; }

 private:
  static constexpr u16 kZ = 1 << 1, kCy = 1 << 2, kS = 1 << 3, kOv = 1 << 4, kG = 1 << 5, kR = 1 << 6,
                       kAlt1 = 1 << 8, kAlt2 = 1 << 9, kB = 1 << 12, kIrq = 1 << 15;

  void step();
  void execute(u8 op);
  u8 pipe();  // the byte in the pipeline; the next one loads behind it
  u8 fetch_code(u16 addr);
  u8 read_bus(u8 bank, u16 addr);  // ROM ($00-$5F) or RAM ($70-$71)
  u8 rom_read(u8 bank, u16 addr) const;
  u8& ram_at(u32 addr) { return ram_[ram_.empty() ? 0 : addr % ram_.size()]; }
  u8 ram_read(u16 addr);
  void ram_write(u16 addr, u8 v);
  u16 ram_read_word(u16 addr);
  void ram_write_word(u16 addr, u16 v);
  void wait_rom_buffer();
  void update_rom_buffer();
  void flush_cache();
  void tick(int clocks) { clock_ += static_cast<u64>(clocks); }
  int mem_clocks() const { return (clsr_ & 1) ? 5 : 6; }
  int fast_clocks() const { return (clsr_ & 1) ? 1 : 2; }

  u16& sreg() { return r_[sreg_]; }
  void set_dreg(u16 v) { set_reg(dreg_, v); }
  void set_reg(int n, u16 v);
  void done();  // after an instruction (not a prefix): back to R0/R0, no ALT, no B
  void flags_sz(u16 v);

  u8 color(u8 source) const;
  void plot();
  u16 rpix();
  u32 pixel_address(u8 x, u8 y, int& bpp) const;

  const std::vector<u8>& rom_;
  std::vector<u8>& ram_;

  std::array<u16, 16> r_{};
  u16 sfr_ = 0;
  u8 pbr_ = 0, rombr_ = 0, rambr_ = 0, cfgr_ = 0, scbr_ = 0, clsr_ = 0, scmr_ = 0, bramr_ = 0;
  u16 cbr_ = 0;
  u8 colr_ = 0, por_ = 0;
  u8 sreg_ = 0, dreg_ = 0;
  u8 pipeline_ = 0x01;          // (NOP)
  bool r15_written_ = true;     // the next fetch loads from R15 without advancing it
  u16 ram_addr_ = 0;            // the last RAM address used (SBK)
  u8 rom_buffer_ = 0;
  u64 rom_ready_at_ = 0;        // the ROM buffer's read ends here
  std::array<u8, 512> cache_{};
  std::array<bool, 32> cache_valid_{};
  u64 clock_ = 0;
  // The pixel cache (timing only: pixels go straight to RAM): the 8-pixel
  // row group being plotted into.
  int pixel_group_ = -1;
};

}  // namespace emu::snes
