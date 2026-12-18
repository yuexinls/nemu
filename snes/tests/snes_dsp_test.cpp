// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The S-DSP's behaviour seen from outside (blargg's spc_dsp6 ROM checks the
// fine timing): the output rate, key-on, ENVX/OUTX/ENDX, looping, key-off
// release, GAIN, mute and soft reset, noise, the echo buffer, and save states.
// Each test drives the DSP through the SPC700's $F2/$F3 like a program would.
#include <algorithm>
#include <cstdio>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/apu.h"

using namespace emu;
using namespace emu::snes;

namespace {

// An APU whose SPC700 loops (BRA * at $0200), with a one-block looping BRR
// sample: directory at $0300, the sample at $0400.
struct Rig {
  Apu apu;
  explicit Rig(int shift = 12) {
    apu.power(Region::Ntsc);
    auto& ram = apu.ram();
    ram[0x200] = 0x2F;  // BRA *
    ram[0x201] = 0xFE;
    apu.core().regs().pc = 0x0200;
    apu.write(0x00F1, 0x00);  // boot ROM off
    // Directory entry 0: start $0400, loop $0400.
    ram[0x300] = 0x00;
    ram[0x301] = 0x04;
    ram[0x302] = 0x00;
    ram[0x303] = 0x04;
    // One block: header (shift, filter 0, loop + end), 16 samples of 7 then -8.
    ram[0x400] = u8(shift << 4 | 0x03);
    for (int i = 1; i <= 4; ++i) ram[0x400 + i] = 0x77;
    for (int i = 5; i <= 8; ++i) ram[0x400 + i] = 0x88;
    reg(0x6C, 0x20);  // FLG: out of reset, unmuted, echo writes off
    reg(0x5D, 0x03);  // DIR = $0300
    reg(0x0C, 127);   // MVOL
    reg(0x1C, 127);
  }
  void reg(u8 r, u8 v) {
    apu.write(0x00F2, r);
    apu.write(0x00F3, v);
  }
  u8 get(u8 r) {
    apu.write(0x00F2, r);
    return apu.read(0x00F3);
  }
  void voice0(u8 gain = 0x7F) {
    reg(0x00, 127);
    reg(0x01, 127);
    reg(0x02, 0x00);  // pitch $1000: one sample per output sample
    reg(0x03, 0x10);
    reg(0x04, 0x00);  // sample 0
    reg(0x05, 0x00);  // GAIN mode
    reg(0x07, gain);
  }
  void run_samples(int n) {
    auto& out = apu.dsp().output();
    const size_t target = out.size() + size_t(n) * 2;
    while (out.size() < target) apu.core().step();
  }
};

}  // namespace

int main() {
  {  // Rate: 32 cycles a sample, 24 crystal clocks a cycle: 32040 Hz at 24.60672 MHz
    Rig r;
    const u64 c0 = r.apu.clock();
    r.run_samples(32040);
    const double secs = double(r.apu.clock() - c0) / Apu::kClockHz;
    CHECK(secs > 0.999 && secs < 1.001);
  }

  {  // Key-on: five samples of start-up, then the sample plays at full GAIN; ENDX on its loop
    Rig r;
    r.voice0(0x7F);  // GAIN direct $7F: env $7F0
    r.reg(0x7C, 0);  // ENDX cleared
    r.reg(0x4C, 0x01);
    r.run_samples(4);
    CHECK(r.get(0x08) == 0);  // ENVX: no envelope during key-on
    r.run_samples(20);
    CHECK_EQ(r.get(0x08), 0x7F);  // ENVX = env >> 4
    CHECK(r.get(0x09) != 0);      // OUTX: playing
    CHECK(r.get(0x7C) & 0x01);    // ENDX: the one-block sample looped
    // The output: positive for the 7s, negative for the -8s, big (shift 12).
    auto& out = r.apu.dsp().output();
    out.clear();
    r.run_samples(32);
    int hi = 0, lo = 0;
    for (size_t i = 0; i < out.size(); i += 2) {
      hi = std::max(hi, int(out[i]));
      lo = std::min(lo, int(out[i]));
    }
    std::printf("voice 0 output range: %d .. %d\n", lo, hi);
    CHECK(hi > 20000 && lo < -20000);
    CHECK(r.get(0x4C) == 0x01);  // (KON reads back what was written)
  }

  {  // Key-off: release by 8 per sample, so silent within 2048 / 8 = 256 samples
    Rig r;
    r.voice0(0x7F);
    r.reg(0x4C, 0x01);
    r.run_samples(30);
    r.reg(0x4C, 0x00);
    r.reg(0x5C, 0x01);
    r.run_samples(100);
    const int partway = r.get(0x08);
    CHECK(partway > 0 && partway < 0x7F);
    r.run_samples(200);
    CHECK_EQ(r.get(0x08), 0);
  }

  {  // GAIN linear increase ($C0 | rate): climbs; ADSR attack $F (fastest): full at once,
     // then decay toward the sustain level (7: ENVX stays >= $70)
    Rig r;
    r.voice0(0xDF);  // linear increase, rate 31 (every sample, +$20)
    r.reg(0x4C, 0x01);
    r.run_samples(6 + 32);  // key-on, then 32 x $20 = $400
    const int env = r.get(0x08);
    CHECK(env >= 0x3C && env <= 0x44);
    Rig a;
    a.voice0();
    a.reg(0x05, 0x8F);  // ADSR on, attack 15 (+$400 a sample)
    a.reg(0x06, 0xE0);  // sustain level 7
    a.reg(0x4C, 0x01);
    a.run_samples(12);  // (KON is taken every other sample, then 5 samples of start-up)
    const int adsr_env = a.get(0x08);
    CHECK(adsr_env >= 0x70 && adsr_env < 0x80);
  }

  {  // Mute and soft reset
    Rig r;
    r.voice0();
    r.reg(0x4C, 0x01);
    r.run_samples(30);
    r.reg(0x6C, 0x60);  // muted
    auto& out = r.apu.dsp().output();
    out.clear();
    r.run_samples(10);
    bool silent = true;
    for (s16 s : out) silent &= s == 0;
    CHECK(silent);
    r.reg(0x6C, 0xA0);  // soft reset: every voice released, envelope 0
    r.run_samples(3);
    CHECK_EQ(r.get(0x08), 0);
  }

  {  // Noise: with NON, the voice plays the noise generator (it changes at the FLG rate)
    Rig r;
    r.voice0();
    r.reg(0x3D, 0x01);              // NON: voice 0
    r.reg(0x6C, u8(0x20 | 0x1F));   // noise at the fastest rate
    r.reg(0x4C, 0x01);
    r.run_samples(30);
    auto& out = r.apu.dsp().output();
    out.clear();
    r.run_samples(64);
    int changes = 0;
    for (size_t i = 2; i < out.size(); i += 2) changes += out[i] != out[i - 2];
    CHECK(changes > 50);
  }

  {  // Echo: with EON and echo writes on, the buffer at ESA fills with the voice
    Rig r;
    r.voice0();
    r.reg(0x6D, 0x80);  // ESA = $8000
    r.reg(0x7D, 0x01);  // EDL = 1: 2 KiB
    r.reg(0x4D, 0x01);  // EON: voice 0
    r.reg(0x6C, 0x00);  // echo writes on
    r.reg(0x4C, 0x01);
    r.run_samples(200);
    int nonzero = 0;
    for (int i = 0; i < 0x800; ++i) nonzero += r.apu.ram()[0x8000 + i] != 0;
    CHECK(nonzero > 200);
    CHECK(r.apu.ram()[0x8800] == 0 && r.apu.ram()[0x8801] == 0);  // (only EDL x 2 KiB)
  }

  {  // Save states: the same samples after loading
    Rig r;
    r.voice0(0xDF);
    r.reg(0x4C, 0x01);
    r.run_samples(17);
    std::vector<u8> state;
    Archive save(state, Archive::Mode::Save);
    r.apu.serialize(save);
    auto& out = r.apu.dsp().output();
    out.clear();
    r.run_samples(100);
    const std::vector<s16> first = out;
    Archive load(state, Archive::Mode::Load);
    r.apu.serialize(load);
    CHECK(load.ok() && load.remaining() == 0);
    out.clear();
    r.run_samples(100);
    CHECK(out == first);
  }

  return test_exit_code("snes_dsp_test");
}
