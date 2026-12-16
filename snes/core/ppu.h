// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

class Cpu;

// The two PPU chips (5C77 + 5C78) as the CPU sees them: registers $2100-$213F,
// VRAM, CGRAM and OAM with their ports and latches, the H/V counter latches,
// the Mode 7 multiplier, and the open-bus behaviour of both chips. (M15: no
// picture yet. The renderer, M18, draws from this state a line at a time.)
class Ppu {
 public:
  void attach(const Cpu& cpu) { cpu_ = &cpu; }  // (the CPU's timing; set once by Snes)

  void power();
  void reset();

  u8 read(u8 reg, u8 cpu_mdr);  // reg: $00-$3F of $21xx
  void write(u8 reg, u8 data);

  // From the CPU's timing.
  void vblank_start();     // OAM address reload (when not in forced blank)
  void latch_counters();   // $2137 read, or WRIO bit 7 going low

  bool forced_blank() const { return inidisp_ & 0x80; }
  bool interlace() const { return setini_ & 0x01; }
  bool overscan() const { return setini_ & 0x04; }
  int vdisp() const { return overscan() ? 240 : 225; }  // the first line of vblank

  // State for tests and (later) the renderer.
  const std::array<u16, 0x8000>& vram() const { return vram_; }
  const std::array<u16, 256>& cgram() const { return cgram_; }
  const std::array<u8, 544>& oam() const { return oam_; }
  u8 reg(u8 r) const { return regs_[r & 0x3F]; }  // the last value written to $21rr
  u16 bg_hofs(int bg) const { return bg_hofs_[bg & 3]; }
  u16 bg_vofs(int bg) const { return bg_vofs_[bg & 3]; }

  void serialize(Archive& ar);

 private:
  u16 vram_address() const;  // with VMAIN's remapping
  bool vram_writable() const;

  const Cpu* cpu_ = nullptr;
  std::array<u16, 0x8000> vram_{};
  std::array<u16, 256> cgram_{};
  std::array<u8, 544> oam_{};
  std::array<u8, 0x40> regs_{};

  u8 inidisp_ = 0x80, setini_ = 0;
  u8 ppu1_mdr_ = 0, ppu2_mdr_ = 0;  // each chip's last value on its data lines

  // VRAM port
  u8 vmain_ = 0;
  u16 vaddr_ = 0;
  u16 vram_latch_ = 0;  // the read prefetch
  // CGRAM port
  u8 cgaddr_ = 0;
  bool cg_high_ = false;  // next access is the high byte
  u8 cg_latch_ = 0;
  // OAM port
  u16 oam_reload_ = 0;  // OAMADD (word address, + priority rotation bit 15)
  u16 oam_addr_ = 0;    // byte address 0-1023 (544 bytes, mirrored)
  u8 oam_latch_ = 0;
  // Scroll and Mode 7 latches
  u16 bg_hofs_[4] = {}, bg_vofs_[4] = {};
  u16 m7_hofs_ = 0, m7_vofs_ = 0;
  u8 bgofs_latch1_ = 0, bgofs_latch2_ = 0, m7_latch_ = 0;
  s16 m7_[6] = {};  // M7A, M7B, M7C, M7D, M7X, M7Y
  // Counter latches
  u16 hcounter_latch_ = 0, vcounter_latch_ = 0;
  bool hlatch_high_ = false, vlatch_high_ = false;
  bool counters_latched_ = false;  // STAT78 bit 6
};

}  // namespace emu::snes
