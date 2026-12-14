// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include "common/archive.h"
#include "common/types.h"

namespace emu::nes {

// Milestone 3 scope: everything on the APU that the *CPU* can observe through
// timing: the frame sequencer (4/5-step, IRQ, the delayed $4017 write), the
// four length counters, and $4015. Waveform generation, envelopes, sweeps and
// the DMC arrive in Milestone 8; their raw register values are kept so that
// work only has to add behaviour.
class Apu {
 public:
  void power_on();
  void reset();

  void tick();  // one CPU cycle

  // `cpu_cycle` is the CPU cycle count including the current cycle; it decides
  // whether a $4017 write takes effect after 3 or 4 cycles.
  void write(u16 addr, u8 value, u64 cpu_cycle);
  u8 read_status();        // $4015; clears the frame IRQ flag
  u8 peek_status() const;  // no side effects

  bool frame_irq() const { return frame_irq_; }
  bool dmc_irq() const { return false; }  // Milestone 8

  void serialize(Archive& ar);

 private:
  enum Channel { Pulse1, Pulse2, Triangle, Noise };

  void clock_half_frame();
  void write_length(Channel ch, u8 value);

  std::array<u8, 0x18> regs_{};  // raw $4000-$4017 writes
  std::array<u8, 4> length_{};
  std::array<bool, 4> halt_{};
  std::array<bool, 4> enabled_{};

  // Frame sequencer
  bool five_step_ = false;
  bool irq_inhibit_ = false;
  bool frame_irq_ = false;
  u32 frame_cycle_ = 0;
  u8 step_ = 0;
  // $4017 writes reset the sequencer 3 or 4 cycles later.
  bool write_pending_ = false;
  u8 write_delay_ = 0;
  bool write_five_step_ = false;
};

}  // namespace emu::nes
