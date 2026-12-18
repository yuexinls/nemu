// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include "common/archive.h"
#include "common/resampler.h"
#include "common/types.h"

namespace emu::nes {

// The 2A03's audio processing unit: two pulse channels, a triangle, a noise
// channel and the delta-modulation channel (DMC), sequenced by the frame
// counter, mixed by the console's nonlinear DAC network, then passed through
// the console's analog filters and resampled for the host.
//
// The DMC reads its samples from CPU memory by halting the CPU. The APU only
// raises a request (dmc_dma_request / dmc_dma_address); the CPU performs the
// read, with the stall cycles, and hands the byte back (dmc_dma_complete).
class Apu {
 public:
  static constexpr double kCpuHz = 1789772.7272727;  // NTSC: 236.25 MHz / 11 / 12

  Apu();
  void power_on();
  void reset();

  void tick();  // one CPU cycle

  // `cpu_cycle` is the CPU cycle count including the current cycle; it decides
  // whether a $4017 write takes effect after 3 or 4 cycles.
  void write(u16 addr, u8 value, u64 cpu_cycle);
  u8 read_status();        // $4015; clears the frame IRQ flag
  u8 peek_status() const;  // no side effects

  bool frame_irq() const { return frame_irq_; }
  bool dmc_irq() const { return dmc_.irq; }

  // DMC sample fetches (performed by the CPU's DMA unit). A request becomes
  // visible from the cycle its halt attempt is scheduled for (nesdev wiki "DMA"):
  // a reload (the buffer emptied) on the next put cycle, a load ($4015 enable
  // with an empty buffer) on the get cycle 3 or 4 cycles after the write. Cycle
  // indices count CPU cycles from power-on, the one about to begin being
  // `Bus::cycles()`; get cycles are the even ones.
  bool dmc_dma_request() const { return dmc_.buffer_empty && dmc_.bytes_left > 0 && cycle_ >= dmc_.dma_due; }
  u16 dmc_dma_address() const { return dmc_.address; }
  u64 cycle_count() const { return cycle_; }
  void dmc_dma_complete(u8 value);

  // Audio out: 16-bit interleaved stereo at `kOutputHz` x rate scale.
  static constexpr int kOutputHz = 48000;
  size_t drain_audio(s16* dst, size_t max_frames) { return resampler_.read(dst, max_frames); }
  size_t audio_available() const { return resampler_.available(); }
  void set_audio_rate_scale(double s) { resampler_.set_rate_scale(s); }

  // For tests and debugger views: each channel's current DAC input
  // (pulse/triangle/noise 0-15, DMC 0-127) and the mixer output (0 to ~1).
  enum Channel { Pulse1, Pulse2, Triangle, Noise, Dmc };
  u8 channel_output(Channel ch) const;
  double mixer_output() const;
  static double mix(int pulse1, int pulse2, int triangle, int noise, int dmc);

  void serialize(Archive& ar);

 private:
  struct Envelope {
    bool start = false, loop = false, constant = false;
    u8 volume = 0, divider = 0, decay = 0;
    void clock();
    u8 output() const { return constant ? volume : decay; }
    void serialize(Archive& ar);
  };
  struct Pulse {
    bool second = false;  // pulse 2: two's-complement sweep negate
    bool enabled = false;
    u8 length = 0;
    Envelope env;
    u8 duty = 0, seq = 0;
    u16 period = 0, timer = 0;
    bool sweep_enabled = false, sweep_negate = false, sweep_reload = false;
    u8 sweep_period = 0, sweep_shift = 0, sweep_divider = 0;
    u16 sweep_target() const;
    bool muted() const { return period < 8 || sweep_target() > 0x7FF; }
    void clock_timer();
    void clock_sweep();
    u8 output() const;
    void serialize(Archive& ar);
  };
  struct TriangleCh {
    bool enabled = false;
    u8 length = 0;
    bool control = false, linear_reload_flag = false;
    u8 linear_reload = 0, linear = 0, seq = 0;
    u16 period = 0, timer = 0;
    void clock_timer();
    void clock_linear();
    u8 output() const;
    void serialize(Archive& ar);
  };
  struct NoiseCh {
    bool enabled = false;
    u8 length = 0;
    Envelope env;
    bool mode = false;
    u16 period = 0, timer = 0;
    u16 shift = 1;
    void clock_timer();
    u8 output() const { return (shift & 1) || length == 0 ? 0 : env.output(); }
    void serialize(Archive& ar);
  };
  struct DmcCh {
    bool irq_enabled = false, loop = false, irq = false;
    u16 rate = 0, timer = 0;
    u8 level = 0;
    u16 sample_address = 0, sample_length = 0;  // as configured by $4012/$4013
    u16 address = 0, bytes_left = 0;           // memory reader
    u8 buffer = 0;
    bool buffer_empty = true;
    u8 shift = 0, bits_left = 8;
    bool silence = true;
    u64 dma_due = 0;  // first cycle a fetch may halt the CPU
    void restart();
    void clock_timer(u64 now);
    void serialize(Archive& ar);
  };

  void clock_quarter_frame();
  void clock_half_frame();
  void output_sample();

  Pulse pulse1_, pulse2_;
  TriangleCh triangle_;
  NoiseCh noise_;
  DmcCh dmc_;
  bool odd_cycle_ = false;  // pulse, noise and DMC timers run at half the CPU rate (APU cycles)
  u64 cycle_ = 0;           // CPU cycles since power-on (== Bus::cycles())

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

  // Output path (not part of save states: it is not machine state).
  // The console's analog stages: two first-order high-pass filters (90 Hz,
  // 440 Hz) and a first-order low-pass (14 kHz), run at the CPU rate.
  double hp90_prev_in_ = 0, hp90_out_ = 0, hp440_prev_in_ = 0, hp440_out_ = 0, lp_out_ = 0;
  double hp90_a_ = 0, hp440_a_ = 0, lp_a_ = 0;
  Resampler resampler_;
};

}  // namespace emu::nes
