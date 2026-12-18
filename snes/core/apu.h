// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <deque>
#include <string>
#include <vector>

#include "common/archive.h"
#include "common/types.h"
#include "snes/core/cartridge.h"
#include "snes/core/dsp.h"
#include "snes/core/spc700.h"

namespace emu::snes {

// The sound unit: the S-SMP (the SPC700, 64 KiB of RAM shared with the DSP,
// the 64-byte boot ROM, three timers, the four ports to the main CPU) and
// the S-DSP, which takes one of its 32 steps per sample every 24 crystal
// clocks (each SPC700 cycle's time).
//
// Clocks: the APU has its own crystal (nominally 24.576 MHz; real units run
// near 24.607 MHz, which is what this uses, as bsnes does); an SPC700 cycle is
// 24 of its clocks (more with TEST's wait states); the timers count edges of
// 8 kHz (T0, T1) and 64 kHz (T2) signals.
//
// The two CPUs: the APU runs behind the main CPU and is caught up to it when
// the CPU touches a port, and at the end of every line. Port writes carry a
// timestamp (in ticks, a unit both clocks divide exactly), so each side reads
// what the other had written by that moment, whichever ran first; the one
// approximation left is that the APU runs whole instructions, so a CPU write
// landing inside the APU instruction that overshoots a catch-up is seen at
// the APU's next read rather than that one.
class Apu final : public Spc700::Bus {
 public:
  static constexpr double kClockHz = 24606720.0;  // 32040 Hz x 768

  Apu() : core_(*this), dsp_(ram_) {}

  void power(Region region);
  void reset();

  // The main CPU's side; `cpu_clock`: its time in master clocks.
  u8 cpu_read(int port, u64 cpu_clock);
  void cpu_write(int port, u8 value, u64 cpu_clock);
  void catch_up(u64 cpu_clock);  // run the APU to the CPU's time

  // Spc700::Bus
  u8 read(u16 addr) override;
  void write(u16 addr, u8 value) override;
  void idle() override;

  Spc700& core() { return core_; }
  std::array<u8, 0x10000>& ram() { return ram_; }
  u64 clock() const { return clock_; }  // APU crystal clocks since power-on
  Dsp& dsp() { return dsp_; }
  const std::array<u8, 128>& dsp_regs() const { return dsp_.regs(); }
  // Loads a .spc file (a snapshot of the APU); false, with `error`, if it is not one.
  bool load_spc(const std::vector<u8>& file, std::string& error);

  void serialize(Archive& ar);

 private:
  struct Timer {
    int stage0 = 0;      // crystal clocks toward the next toggle of stage 1
    bool stage1 = false;
    bool line = false;   // stage 1's last level (stage 2 counts falling edges)
    bool enable = false;
    u8 target = 0;       // 0 = 256
    u8 stage2 = 0;
    u8 stage3 = 0;       // the 4-bit counter ($FD-$FF)
    u8 pad[2] = {};      // (no padding in a save state: see Archive::io)
  };
  struct Timed {
    u64 ticks;
    u8 value;
  };

  void tick(int clocks);  // advance time and the timers
  int cycle_clocks(u16 addr) const;
  void timer_step(Timer& t, int period, int clocks);
  void timer_edge(Timer& t);
  u8 io_read(u16 addr);
  void io_write(u16 addr, u8 value);
  u64 cpu_ticks(u64 cpu_clock) const { return cpu_base_ticks_ + (cpu_clock - cpu_base_clock_) * ticks_per_master_; }
  void apply_in(int port, u64 until);   // CPU writes up to `until` become visible to the APU
  void apply_out(int port, u64 until);  // APU writes up to `until` become visible to the CPU
  void rebase();

  Spc700 core_;
  std::array<u8, 0x10000> ram_{};
  Dsp dsp_;
  u8 dsp_addr_ = 0;
  int dsp_clocks_ = 0;  // crystal clocks toward the DSP's next step

  // Time: APU ticks and the CPU's position on the same scale.
  u64 clock_ = 0;   // crystal clocks
  u64 ticks_ = 0;   // the APU's time in ticks
  u64 ticks_per_apu_ = 1, ticks_per_master_ = 1;
  u64 cpu_base_clock_ = 0, cpu_base_ticks_ = 0;

  // Registers
  u8 test_ = 0x0A;
  bool ipl_enabled_ = true;
  u8 aux_[2] = {};  // $F8, $F9
  Timer timers_[3];

  // Ports: what each side currently sees, and the other side's writes not yet seen.
  std::array<u8, 4> in_{}, out_{};
  std::array<std::deque<Timed>, 4> in_pending_, out_pending_;
};

}  // namespace emu::snes
