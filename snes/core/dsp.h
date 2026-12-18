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

// The S-DSP: 8 voices of BRR samples with Gaussian interpolation, ADSR/GAIN
// envelopes, noise, pitch modulation, and an echo with an 8-tap FIR filter,
// mixed to 16-bit stereo at 32 kHz.
//
// Cycle accuracy: a sample is 32 steps, one per SPC700 cycle, and step() runs
// one. Each step does what the chip does at that point of its pipeline:
// voices are processed staggered across the steps (stages V1-V9), registers
// are read and sound RAM is touched (directory, BRR blocks, the echo buffer)
// at the step the hardware does, so a program that writes a register or a
// sample mid-sample sees the chip's own timing. The schedule and the
// per-stage work follow blargg's hardware research (his SPC_DSP notes and
// spc_dsp6 test); this is Nukora's own implementation of them.
class Dsp {
 public:
  explicit Dsp(std::array<u8, 0x10000>& ram) : ram_(ram) {}

  void power();
  void reset();  // FLG = $E0: voices off, muted, echo writes off

  u8 read(u8 addr) const { return regs_[addr & 0x7F]; }
  void write(u8 addr, u8 value);
  void step();  // one of the 32 steps of a sample

  // The samples made since the last clear: left, right, left, right...
  std::vector<s16>& output() { return out_; }
  const std::array<u8, 128>& regs() const { return regs_; }
  // Loads registers as a .spc file stores them (no write side effects).
  void load_regs(const u8* regs);

  void serialize(Archive& ar);

 private:
  enum EnvMode : u8 { Release, Attack, Decay, Sustain };
  struct Voice {
    int buf[24] = {};       // 12 decoded samples, kept twice (wrap-free reads)
    int buf_pos = 0;        // where the next four go
    int interp_pos = 0;     // 4.12 fixed point position between samples
    int brr_addr = 0;       // the current BRR block
    int brr_offset = 1;     // the byte in it (1-8)
    int kon_delay = 0;      // samples of key-on start-up left (5 -> 0)
    EnvMode env_mode = Release;
    u8 pad_mode[3] = {};  // (no padding in a save state: see Archive::io)
    int env = 0;            // 11 bits
    int hidden_env = 0;     // the envelope before clamping (GAIN mode 7 uses it)
    u8 t_envx_out = 0;
    u8 pad[3] = {};  // (no padding in a save state: see Archive::io)
  };

  u8& vreg(int v, int r) { return regs_[v * 0x10 + r]; }

  // Voice stages (blargg's V1-V9) and the per-sample global steps.
  void v1(int v);
  void v2(int v);
  void v3a(int v);
  void v3b(int v);
  void v3c(int v);
  void v3(int v) { v3a(v); v3b(v); v3c(v); }
  void v4(int v);
  void v5(int v);
  void v6(int v);
  void v7(int v);
  void v8(int v);
  void v9(int v);
  void v7_v4_v1(int v) { v7(v); v1(v + 3); v4(v + 1); }
  void v8_v5_v2(int v) { v8(v); v5(v + 1); v2(v + 2); }
  void v9_v6_v3(int v) { v9(v); v6(v + 1); v3(v + 2); }
  void echo22();
  void echo23();
  void echo24();
  void echo25();
  void echo26();
  void echo27();
  void echo28();
  void echo29();
  void echo30();
  void misc27();
  void misc28();
  void misc29();
  void misc30();

  void decode_brr(Voice& v);
  int interpolate(const Voice& v) const;
  void run_envelope(Voice& v);
  void voice_output(int v, int ch);
  bool counter_fires(int rate) const;  // the shared rate counter
  int fir(int tap, int ch) const;
  void echo_read(int ch);
  void echo_write(int ch);
  int echo_output(int ch) const;

  std::array<u8, 0x10000>& ram_;
  std::array<u8, 128> regs_{};
  Voice voices_[8];
  std::vector<s16> out_;

  int phase_ = 0;
  int counter_ = 0;
  int noise_ = 0x4000;
  bool every_other_sample_ = true;
  u8 kon_ = 0, new_kon_ = 0;
  u8 endx_buf_ = 0, envx_buf_ = 0, outx_buf_ = 0;
  int echo_hist_[16][2] = {};  // 8 samples, kept twice
  int echo_hist_pos_ = 0;
  int echo_offset_ = 0, echo_length_ = 0;

  // Values latched by one step for a later one ("t_" for temporary, as the chip pipelines them).
  u8 t_pmon_ = 0, t_non_ = 0, t_eon_ = 0, t_dir_ = 0, t_koff_ = 0, t_srcn_ = 0, t_esa_ = 0, t_echo_enabled_ = 0;
  u8 t_adsr0_ = 0, t_brr_header_ = 0, t_brr_byte_ = 0, t_looped_ = 0;
  int t_dir_addr_ = 0, t_brr_next_addr_ = 0, t_pitch_ = 0, t_output_ = 0, t_echo_ptr_ = 0;
  int t_main_out_[2] = {}, t_echo_out_[2] = {}, t_echo_in_[2] = {};
};

}  // namespace emu::snes
