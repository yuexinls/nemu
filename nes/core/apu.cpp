// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/apu.h"

#ifndef NEMU_APU_ODD_IS_4
#define NEMU_APU_ODD_IS_4 1  // 1: odd CPU cycle -> 4-cycle delay
#endif

namespace emu::nes {

namespace {

constexpr u8 kLengthTable[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                 12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};

// Frame sequencer events, in CPU cycles since the sequencer was last reset.
// Mode 0 sets the IRQ flag on its last three cycles; mode 1 never does.
constexpr u32 kStepCycles[2][6] = {{7457, 14913, 22371, 29828, 29829, 29830},
                                   {7457, 14913, 22371, 29829, 37281, 37282}};
enum class Event : u8 { None, Quarter, Half };  // Half implies Quarter
constexpr Event kStepEvents[2][6] = {
    {Event::Quarter, Event::Half, Event::Quarter, Event::None, Event::Half, Event::None},
    {Event::Quarter, Event::Half, Event::Quarter, Event::None, Event::Half, Event::None}};

}  // namespace

void Apu::power_on() {
  regs_.fill(0);
  length_.fill(0);
  halt_.fill(false);
  enabled_.fill(false);
  five_step_ = irq_inhibit_ = frame_irq_ = false;
  frame_cycle_ = 0;
  step_ = 0;
  write_pending_ = false;
  write_delay_ = 0;
}

void Apu::reset() {
  // Like writing $00 to $4015; the frame counter restarts in its last mode.
  length_.fill(0);
  enabled_.fill(false);
  frame_irq_ = false;
  frame_cycle_ = 0;
  step_ = 0;
  write_pending_ = false;
}

void Apu::clock_half_frame() {
  for (int i = 0; i < 4; ++i)
    if (!halt_[i] && length_[i] > 0) --length_[i];
  // Sweep units are clocked here too (Milestone 8).
}

void Apu::tick() {
  ++frame_cycle_;
  const int mode = five_step_ ? 1 : 0;
  if (frame_cycle_ == kStepCycles[mode][step_]) {
    if (mode == 0 && step_ >= 3 && !irq_inhibit_) frame_irq_ = true;
    if (kStepEvents[mode][step_] == Event::Half) clock_half_frame();
    // (Quarter-frame events clock envelopes and the triangle's linear counter:
    // Milestone 8.)
    if (++step_ == 6) {
      step_ = 0;
      frame_cycle_ = 0;
    }
  }

  if (write_pending_ && --write_delay_ == 0) {
    write_pending_ = false;
    five_step_ = write_five_step_;
    frame_cycle_ = 0;
    step_ = 0;
    if (five_step_) clock_half_frame();  // 5-step mode clocks immediately
  }
}

void Apu::write_length(Channel ch, u8 value) {
  if (enabled_[ch]) length_[ch] = kLengthTable[value >> 3];
}

void Apu::write(u16 addr, u8 value, u64 cpu_cycle) {
  if (addr >= 0x4000 && addr <= 0x4017) regs_[addr - 0x4000] = value;
  switch (addr) {
    case 0x4000: halt_[Pulse1] = (value & 0x20) != 0; break;
    case 0x4003: write_length(Pulse1, value); break;
    case 0x4004: halt_[Pulse2] = (value & 0x20) != 0; break;
    case 0x4007: write_length(Pulse2, value); break;
    case 0x4008: halt_[Triangle] = (value & 0x80) != 0; break;  // also the linear counter's control flag
    case 0x400B: write_length(Triangle, value); break;
    case 0x400C: halt_[Noise] = (value & 0x20) != 0; break;
    case 0x400F: write_length(Noise, value); break;
    case 0x4015:
      for (int i = 0; i < 4; ++i) {
        enabled_[i] = (value >> i) & 1;
        if (!enabled_[i]) length_[i] = 0;
      }
      break;  // bit 4 (DMC enable) and the DMC IRQ flag: Milestone 8
    case 0x4017:
      irq_inhibit_ = (value & 0x40) != 0;
      if (irq_inhibit_) frame_irq_ = false;
      write_pending_ = true;
      write_five_step_ = (value & 0x80) != 0;
      write_delay_ = ((cpu_cycle & 1) == NEMU_APU_ODD_IS_4) ? 4 : 3;
      break;
    default:
      break;
  }
}

u8 Apu::peek_status() const {
  u8 v = 0;
  for (int i = 0; i < 4; ++i)
    if (length_[i] > 0) v |= static_cast<u8>(1 << i);
  if (frame_irq_) v |= 0x40;
  return v;
}

u8 Apu::read_status() {
  const u8 v = peek_status();
  frame_irq_ = false;
  return v;
}

void Apu::serialize(Archive& ar) {
  ar.io(regs_);
  ar.io(length_);
  ar.io(halt_);
  ar.io(enabled_);
  ar.io(five_step_);
  ar.io(irq_inhibit_);
  ar.io(frame_irq_);
  ar.io(frame_cycle_);
  ar.io(step_);
  ar.io(write_pending_);
  ar.io(write_delay_);
  ar.io(write_five_step_);
}

}  // namespace emu::nes
