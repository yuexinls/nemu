// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <limits>

#include "common/archive.h"
#include "common/types.h"
#include "snes/core/cartridge.h"
#include "snes/core/w65816.h"

namespace emu::snes {

class Snes;
class Ppu;

// A standard controller on one of the two ports: a 16-bit shift register.
// `buttons` uses the JOYn register layout: bit 15 B, Y, Select, Start, Up,
// Down, Left, Right, A, X, L, bit 4 R (bits 0-3: zero, the pad's ID).
struct Pad {
  u16 buttons = 0;
  u16 shift = 0;
  bool latched = false;
  u8 pad = 0;  // (no padding in a save state: see Archive::io)
  void latch(bool on) {
    latched = on;
    if (on) shift = buttons;
  }
  u8 data() {  // one bit per read; 1s after the 16th
    if (latched) return (buttons >> 15) & 1;
    const u8 bit = (shift >> 15) & 1;
    shift = u16(shift << 1 | 1);
    return bit;
  }
};

// The 5A22: the 65C816 plus what Nintendo put around it. This class is the
// CPU's bus: it charges every access its time (6, 8 or 12 master clocks by
// address; internal cycles 6) and owns the master-clock timing: H/V counters,
// line and frame lengths (NTSC/PAL, interlace), DRAM refresh, NMI and the H/V
// timer IRQ, auto-joypad reading, DMA and HDMA, and the multiply/divide unit
// ($4200-$421F, $4300-$437F, $4016-$4017).
//
// Timing model: time is in master clocks (21.477 MHz NTSC, 21.281 MHz PAL);
// a line is 1364 clocks (340 dots, two of them 6 clocks long); NTSC
// non-interlaced odd fields have one 1360-clock line (240), PAL interlaced
// odd fields one of 1368 (311). Reads see the bus 4 clocks before the end of
// their cycle, writes land at its end. Events within a line (NMI, IRQ, HDMA,
// refresh) are handled when time passes them, so a CPU cycle costs a few
// additions unless something happens in it.
class Cpu final : public W65816::Bus {
 public:
  Cpu(Snes& snes, Ppu& ppu) : snes_(snes), ppu_(ppu), core_(*this) {}

  void power(Region region);
  void reset();

  W65816& core() { return core_; }
  const W65816& core() const { return core_; }

  // Timing, for the PPU and the system.
  Region region() const { return region_; }
  u64 clock() const { return clock_; }
  int hcounter() const { return h_; }  // master clocks into the line
  int vcounter() const { return v_; }
  int hdot() const;                    // H in dots, as the counter latch reads it
  bool field() const { return field_; }
  u64 frames() const { return frames_; }
  int line_length() const;
  int lines_per_frame() const;
  static double master_clock_hz(Region r) { return r == Region::Pal ? 21281370.0 : 21477272.7; }
  bool counter_latch_enabled() const { return wrio_ & 0x80; }

  Pad& pad(int port) { return pads_[port & 1]; }

  // W65816::Bus
  u8 read(u32 addr, W65816::Cycle kind) override;
  void write(u32 addr, u8 value) override;
  void idle() override;
  u8 mdr() const { return mdr_; }  // the last value on the CPU's data bus (open bus)

  // $4016-$4017, $4200-$421F, $4300-$437F (the system's memory map calls these).
  u8 io_read(u16 addr);
  void io_write(u16 addr, u8 data);

  void serialize(Archive& ar);

 private:
  struct Channel {  // a DMA/HDMA channel, $43x0-$43xF
    u8 params = 0xFF;        // DMAPx
    u8 bbad = 0xFF;          // BBADx: B-bus register ($21xx)
    u16 a1 = 0xFFFF;         // A1Tx: A-bus address
    u8 a1b = 0xFF;           // A1Bx: its bank
    u8 pad0 = 0;             // (explicit gaps: no padding in a save state, see Archive::io)
    u16 das = 0xFFFF;        // DASx: byte count (DMA) / indirect address (HDMA)
    u8 dasb = 0xFF;          // DASBx: indirect bank
    u8 pad1 = 0;
    u16 a2 = 0xFFFF;         // A2Ax: HDMA table address
    u8 nltr = 0xFF;          // NLTRx: HDMA line counter (bit 7: repeat)
    u8 unused = 0xFF;        // $43xB/$43xF: a read/write byte with no function
    bool hdma_completed = false;
    bool hdma_do_transfer = false;
  };

  int speed(u32 addr) const;
  void step(int clocks);  // advance time, handling events as they pass
  void line_events();     // the events at the current H
  int next_event_h() const;
  void end_of_line();
  void nmi_check();
  void irq_fire();

 public:
  // The cartridge's /IRQ (the Super FX's STOP): the CPU sees TIMEUP or it.
  void set_cart_irq(bool level);

 private:
  void joypad_step();

  void dma_edge(int speed);
  void alu_edge();
  void dma_run();
  void hdma_init();
  void hdma_run();
  bool dma_a_valid(u32 addr) const;
  u8 dma_read_a(u32 addr);  // 8 clocks
  void dma_transfer(Channel& c, u32 a_addr, u8 b_index);

  Snes& snes_;
  Ppu& ppu_;
  W65816 core_;

  Region region_ = Region::Ntsc;
  u64 clock_ = 0;
  int h_ = 0, v_ = 0;
  bool field_ = false;
  u64 frames_ = 0;
  u8 mdr_ = 0;

  // I/O registers
  u8 nmitimen_ = 0;  // $4200
  u8 wrio_ = 0xFF;   // $4201
  u8 wrmpya_ = 0xFF, wrmpyb_ = 0xFF;
  u16 wrdiva_ = 0xFFFF;
  u8 wrdivb_ = 0xFF;
  u16 htime_ = 0x1FF, vtime_ = 0x1FF;
  u8 hdmaen_ = 0;
  u8 dma_enable_ = 0;  // MDMAEN's channels still to run
  bool fast_rom_ = false;
  u16 rddiv_ = 0, rdmpy_ = 0;
  std::array<u16, 4> joy_{};

  // Interrupts
  bool rdnmi_ = false;   // RDNMI bit 7 (the vblank NMI flag)
  bool timeup_ = false;  // TIMEUP bit 7 (the IRQ flag; drives the CPU's IRQ line)
  bool cart_irq_ = false;  // the cartridge's IRQ line (a coprocessor's), ORed with TIMEUP

  // The multiply/divide unit works one step per CPU cycle.
  int mul_steps_ = 0, div_steps_ = 0;
  u32 alu_shift_ = 0;

  // DMA/HDMA
  std::array<Channel, 8> ch_{};
  bool dma_pending_ = false, hdma_pending_ = false, hdma_init_pending_ = false;
  bool dma_active_ = false;

  // Auto-joypad: 33 steps of 128 clocks from line vdisp.
  int joy_counter_ = 33;
  u64 joy_busy_until_ = 0;  // HVBJOY bit 0: 4224 clocks (33 x 128) from the start
  u64 joy_next_ = std::numeric_limits<u64>::max();
  std::array<Pad, 2> pads_{};

  int refresh_stall_ = 0;  // DRAM refresh time not yet spent
};

}  // namespace emu::snes
