// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/tests/test_util.h"
#include "nes/core/apu.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {
void tick(Apu& a, int n) {
  for (int i = 0; i < n; ++i) a.tick();
}
// Ticks until the frame IRQ flag appears; returns the tick count (or -1).
int ticks_until_irq(Apu& a, int limit) {
  for (int i = 1; i <= limit; ++i) {
    a.tick();
    if (a.frame_irq()) return i;
  }
  return -1;
}
std::vector<u8> trace(Apu& a, Apu::Channel ch, int n) {
  std::vector<u8> v;
  for (int i = 0; i < n; ++i) {
    a.tick();
    v.push_back(a.channel_output(ch));
  }
  return v;
}
u8 peak(Apu& a, Apu::Channel ch, int n) {
  const auto v = trace(a, ch, n);
  return *std::max_element(v.begin(), v.end());
}
// Cycles between two successive moments the output changes to `level` (-1 if not seen).
int period_of(Apu& a, Apu::Channel ch, u8 level, int limit) {
  u8 prev = a.channel_output(ch);
  int first = -1;
  for (int i = 0; i < limit; ++i) {
    a.tick();
    const u8 cur = a.channel_output(ch);
    if (cur == level && prev != level) {
      if (first >= 0) return i - first;
      first = i;
    }
    prev = cur;
  }
  return -1;
}
Apu fresh() {
  Apu a;
  a.power_on();
  return a;
}
// Pulse 1 set up as an audible square: constant volume 15, length halted.
void pulse1(Apu& a, u8 duty, u16 period, u8 sweep = 0x00) {
  a.write(0x4015, 0x01, 0);
  a.write(0x4000, static_cast<u8>((duty << 6) | 0x30 | 15), 0);
  a.write(0x4001, sweep, 0);
  a.write(0x4002, static_cast<u8>(period & 0xFF), 0);
  a.write(0x4003, static_cast<u8>(0x08 | (period >> 8)), 0);
}

constexpr double kPi = 3.14159265358979323846;
double amplitude_at(const std::vector<double>& x, double freq, double rate) {
  const double w = 2 * kPi * freq / rate, c = 2 * std::cos(w);
  double s1 = 0, s2 = 0;
  for (double v : x) {
    const double s0 = v + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  return 2 * std::sqrt(std::max(s1 * s1 + s2 * s2 - c * s1 * s2, 0.0)) / static_cast<double>(x.size());
}
std::vector<double> audio(Apu& a, double seconds) {
  std::vector<double> out;
  std::vector<s16> buf(2 * 4096);
  const long n = static_cast<long>(seconds * Apu::kCpuHz);
  for (long i = 0; i < n; ++i) {
    a.tick();
    if ((i & 0x3FFF) == 0 || i == n - 1)
      for (size_t got; (got = a.drain_audio(buf.data(), 4096)) > 0;)
        for (size_t k = 0; k < got; ++k) out.push_back(buf[2 * k] / 32767.0);
  }
  return out;
}

}  // namespace

int main(int, char**) {
  // ===== pulse: pitch, duty, mute rules, sweep, envelope =====
  {
    Apu a = fresh();
    pulse1(a, 2, 100);
    CHECK_EQ(period_of(a, Apu::Pulse1, 15, 10000), 16 * 101);  // f = CPU / (16 (t + 1))
  }
  {
    // The sequencer counts DOWN from 0 after a $4003 write: with the 12.5 % duty
    // (high only at step 1) the first high comes 7 timer periods later.
    Apu a = fresh();
    pulse1(a, 0, 100);
    int first_high = -1;
    for (int i = 0; i < 4000 && first_high < 0; ++i) {
      a.tick();
      if (a.channel_output(Apu::Pulse1)) first_high = i;
    }
    CHECK(first_high >= 6 * 202 && first_high <= 7 * 202 + 2);
    // A $4003 write restarts the sequence: right after a rising edge of the 50 %
    // duty (high at steps 4..1), the write drops the output (step 0 is low).
    Apu b = fresh();
    pulse1(b, 2, 100);
    u8 prev = 0;
    for (int i = 0; i < 4000; ++i) {
      b.tick();
      const u8 cur = b.channel_output(Apu::Pulse1);
      if (cur && !prev) break;
      prev = cur;
    }
    b.tick();
    CHECK_EQ(b.channel_output(Apu::Pulse1), 15);
    b.write(0x4003, 0x08, 0);
    b.tick();
    CHECK_EQ(b.channel_output(Apu::Pulse1), 0);
  }
  for (u8 duty = 0; duty < 4; ++duty) {
    Apu a = fresh();
    pulse1(a, duty, 100);
    const auto v = trace(a, Apu::Pulse1, 16 * 101 * 4);
    const auto high = std::count(v.begin(), v.end(), 15);
    const long expect[4] = {1, 2, 4, 6};  // eighths
    CHECK_EQ(high, expect[duty] * 2 * 101 * 4);
  }
  {
    Apu a = fresh();
    pulse1(a, 2, 7);  // periods below 8 are silent
    CHECK_EQ(peak(a, Apu::Pulse1, 1000), 0);
    pulse1(a, 2, 8);
    CHECK_EQ(peak(a, Apu::Pulse1, 1000), 15);
    pulse1(a, 2, 0x400);  // sweep disabled, shift 0: target 2 x period > $7FF still mutes
    CHECK_EQ(peak(a, Apu::Pulse1, 40000), 0);
    pulse1(a, 2, 0x400, 0x08);  // ... unless negated
    CHECK_EQ(peak(a, Apu::Pulse1, 40000), 15);
    pulse1(a, 2, 0x3FF);
    CHECK_EQ(peak(a, Apu::Pulse1, 40000), 15);
  }
  {
    // Sweep down by period >> 1 at the first half frame: pulse 1 lands one lower than pulse 2.
    Apu a = fresh();
    a.write(0x4015, 0x03, 0);
    for (u16 base : {0x4000, 0x4004}) {
      a.write(base, 0xBF, 0);
      a.write(static_cast<u16>(base + 1), 0x89, 0);  // enabled, period 0, negate, shift 1
      a.write(static_cast<u16>(base + 2), 0x00, 0);
      a.write(static_cast<u16>(base + 3), 0x09, 0);  // period $100
    }
    Apu b = a;
    tick(a, 14913);
    tick(b, 14913);
    CHECK_EQ(period_of(a, Apu::Pulse1, 15, 10000), 16 * (0x100 - 0x80 - 1 + 1));
    CHECK_EQ(period_of(b, Apu::Pulse2, 15, 10000), 16 * (0x100 - 0x80 + 1));
  }
  {
    Apu a = fresh();  // sweep up, divider period 1: changes every other half frame
    a.write(0x4015, 0x01, 0);
    a.write(0x4000, 0xBF, 0);
    a.write(0x4001, 0x92, 0);  // enabled, period 1, shift 2
    a.write(0x4002, 0x00, 0);
    a.write(0x4003, 0x09, 0);  // $100
    tick(a, 14913);            // half frame 1: reload only (divider was reloading)
    CHECK_EQ(period_of(a, Apu::Pulse1, 15, 10000), 16 * (0x140 + 1));
  }
  {
    Apu a = fresh();  // sweep enabled with shift 0: no period change
    pulse1(a, 2, 0x100, 0x80);
    tick(a, 3 * 29830);
    CHECK_EQ(period_of(a, Apu::Pulse1, 15, 10000), 16 * 0x101);
  }
  {
    // A $4001 write sets the reload flag: the divider restarts at its period
    // instead of continuing its count.
    for (int rewrite = 0; rewrite < 2; ++rewrite) {
      Apu a = fresh();
      pulse1(a, 2, 0x100, 0xB2);  // enabled, divider period 3, shift 2
      tick(a, 29830 + 14913 + 50);  // half frames 1 (update to $140), 2, 3: divider now 1
      if (rewrite) a.write(0x4001, 0xB2, 0);
      tick(a, 29830 - 100);         // past half frames 4 and 5
      // reloaded: divider 3 at hf4, 2 at hf5, no second update; else 0 at hf4, update at hf5
      CHECK_EQ(period_of(a, Apu::Pulse1, 15, 20000), rewrite ? 16 * 0x141 : 16 * (0x190 + 1));
    }
  }
  {
    // Envelope: decays one step per quarter frame from 15; loop wraps; constant ignores it.
    Apu a = fresh();
    a.write(0x4015, 0x01, 0);
    a.write(0x4000, 0xC0, 0);  // duty 3, envelope (not constant), divider period 0, no loop
    a.write(0x4002, 0x20, 0);
    a.write(0x4003, 0x08, 0);  // start flag
    CHECK_EQ(peak(a, Apu::Pulse1, 7450), 0);  // decay level is 0 until the first quarter frame
    tick(a, 7);                               // quarter frame at 7457: start -> 15
    CHECK_EQ(peak(a, Apu::Pulse1, 7000), 15);
    tick(a, 14913 - 7457 - 7000);             // 14913: 14
    CHECK_EQ(peak(a, Apu::Pulse1, 7000), 14);
    for (int q = 0; q < 20; ++q) tick(a, 7457);
    CHECK_EQ(peak(a, Apu::Pulse1, 7000), 0);  // ran down and stays at 0
    Apu b = fresh();
    b.write(0x4015, 0x01, 0);
    b.write(0x4000, 0xE0, 0);                 // loop (also halts the length counter)
    b.write(0x4002, 0x20, 0);
    b.write(0x4003, 0x08, 0);
    tick(b, 4 * 29830 + 7457 + 100);          // quarter frames 1-16: 15 .. 0; 17: 15 again
    CHECK_EQ(peak(b, Apu::Pulse1, 7000), 15);
    Apu c = fresh();
    c.write(0x4015, 0x01, 0);
    c.write(0x4000, 0xD7, 0);                 // constant volume 7
    c.write(0x4002, 0x20, 0);
    c.write(0x4003, 0x08, 0);
    CHECK_EQ(peak(c, Apu::Pulse1, 1000), 7);
    Apu d = fresh();
    d.write(0x4015, 0x01, 0);
    d.write(0x4000, 0xC3, 0);                 // divider period 3: one step per 4 quarter frames
    d.write(0x4002, 0x20, 0);
    d.write(0x4003, 0x08, 0);
    tick(d, 7457 * 5 + 100);                  // quarter frames 1 (start) .. 5: 15 -> 14
    CHECK_EQ(peak(d, Apu::Pulse1, 3000), 14);
    tick(d, 44743 - 7457 * 5 - 3100 + 100);   // quarter frame 6: divider reloaded to 3, still 14
    CHECK_EQ(peak(d, Apu::Pulse1, 3000), 14);
    // 5-step mode clocks the envelope as soon as the $4017 write lands.
    Apu e = fresh();
    e.write(0x4015, 0x01, 0);
    e.write(0x4000, 0xC0, 0);
    e.write(0x4002, 0x20, 0);
    e.write(0x4003, 0x08, 0);
    e.write(0x4017, 0x80, 0);
    tick(e, 10);
    CHECK_EQ(peak(e, Apu::Pulse1, 1000), 15);
  }

  // ===== triangle: pitch, linear counter =====
  {
    Apu a = fresh();
    a.write(0x4015, 0x04, 0);
    a.write(0x4008, 0xFF, 0);  // control set: linear counter held at its reload value
    a.write(0x400A, 10, 0);
    a.write(0x400B, 0x08, 0);
    tick(a, 7457);             // first quarter frame loads the linear counter
    CHECK_EQ(period_of(a, Apu::Triangle, 0, 10000), 32 * 11);  // f = CPU / (32 (t + 1))
    CHECK_EQ(peak(a, Apu::Triangle, 400), 15);
  }
  {
    Apu a = fresh();
    a.write(0x4015, 0x04, 0);
    a.write(0x4008, 0x02, 0);  // control clear, reload value 2
    a.write(0x400A, 10, 0);
    a.write(0x400B, 0x08, 0);
    tick(a, 14913 + 10);       // quarter frames 1 (load 2) and 2 (-> 1): still running
    const auto running = trace(a, Apu::Triangle, 400);
    CHECK(*std::max_element(running.begin(), running.end()) != *std::min_element(running.begin(), running.end()));
    tick(a, 22371 - 14913 - 410 + 10);  // quarter frame 3: 0, sequencer stops
    const auto held = trace(a, Apu::Triangle, 2000);
    CHECK(*std::max_element(held.begin(), held.end()) == *std::min_element(held.begin(), held.end()));
  }

  {
    Apu a = fresh();  // control flag set: the linear counter is reloaded every quarter frame
    a.write(0x4015, 0x04, 0);
    a.write(0x4008, 0x82, 0);
    a.write(0x400A, 10, 0);
    a.write(0x400B, 0x08, 0);
    tick(a, 10 * 29830);
    const auto v = trace(a, Apu::Triangle, 400);
    CHECK(*std::max_element(v.begin(), v.end()) != *std::min_element(v.begin(), v.end()));
  }

  // ===== noise: LFSR length in both modes, period table =====
  {
    Apu a = fresh();
    a.write(0x4015, 0x08, 0);
    a.write(0x400C, 0x3F, 0);  // constant 15, halted
    a.write(0x400E, 0x80, 0);  // short mode (93-step sequence), period 4 cycles
    a.write(0x400F, 0x08, 0);
    tick(a, 5000);
    const auto v = trace(a, Apu::Noise, 2 * 93 * 4);
    CHECK(std::equal(v.begin(), v.begin() + 93 * 4, v.begin() + 93 * 4));
    CHECK(!std::equal(v.begin(), v.begin() + 31 * 4, v.begin() + 31 * 4));  // not a shorter period
    a.write(0x400E, 0x00, 0);  // long mode: 32767 steps
    const auto w = trace(a, Apu::Noise, 2 * 93 * 4);
    CHECK(!std::equal(w.begin(), w.begin() + 93 * 4, w.begin() + 93 * 4));
    a.write(0x400E, 0x84, 0);  // short mode, period 64 cycles: repeats every 93 x 64
    const auto x = trace(a, Apu::Noise, 2 * 93 * 64 + 64);
    bool repeats = true;
    for (size_t i = 64; i < 93 * 64 + 64; ++i) repeats &= x[i] == x[i + 93 * 64];
    CHECK(repeats);
    const auto ones = std::count(x.begin(), x.end(), 15);
    CHECK(ones > 0 && ones < static_cast<long>(x.size()));
    a.write(0x400E, 0x00, 0);  // long mode repeats after exactly 32767 steps
    const auto y = trace(a, Apu::Noise, 32767 * 4 + 4000);
    bool long_repeats = true;
    for (size_t i = 0; i < 4000; ++i) long_repeats &= y[i] == y[i + 32767 * 4];
    CHECK(long_repeats);
  }
  {
    Apu a = fresh();  // the noise envelope is clocked by the frame sequencer too
    a.write(0x4015, 0x08, 0);
    a.write(0x400C, 0x00, 0);  // envelope, divider period 0
    a.write(0x400E, 0x00, 0);
    a.write(0x400F, 0x08, 0);
    tick(a, 7457 + 10);
    CHECK_EQ(peak(a, Apu::Noise, 3000), 15);
    tick(a, 4 * 29830);
    CHECK_EQ(peak(a, Apu::Noise, 3000), 0);
  }

  // ===== DMC: output unit, memory reader, IRQ, looping, $4015 =====
  {
    Apu a = fresh();
    a.write(0x4010, 0x0F, 0);  // fastest rate (54 cycles)
    a.write(0x4011, 64, 0);
    a.write(0x4012, 0x00, 0);
    a.write(0x4013, 0x00, 0);  // 1 byte
    CHECK(!a.dmc_dma_request());
    a.write(0x4015, 0x10, 1);  // written on cycle 0 (Bus::cycles() is 1 during it)
    CHECK_EQ(a.peek_status() & 0x10, 0x10);
    // Load DMA: halt attempted on the even (get) cycle among the 3rd/4th after the write: cycle 4.
    tick(a, 1);                // cycle 0 ends: the next cycle is 1
    tick(a, 2);
    CHECK(!a.dmc_dma_request());  // next cycle 3: not yet
    tick(a, 1);
    CHECK(a.dmc_dma_request());   // next cycle 4
    CHECK_EQ(a.dmc_dma_address(), 0xC000);
    a.dmc_dma_complete(0x01);  // bits, LSB first: +2, then seven times -2
    CHECK(!a.dmc_dma_request());
    CHECK_EQ(a.peek_status() & 0x10, 0);  // no bytes left (the buffer still holds one)
    CHECK_EQ(a.peek_status() & 0x80, 0);  // IRQ not enabled
    // The output unit steps every 54 CPU cycles, on APU cycles: the empty first
    // byte runs out, the sample loads, and its first bit (1) gives +2.
    int ticks = 0;
    while (a.channel_output(Apu::Dmc) == 64 && ticks < 2000) {
      a.tick();
      ++ticks;
    }
    // first output clock on the first APU cycle (tick 2); the 9th, the first data bit,
    // 8 x 54 ticks later; 4 ticks were already run above
    CHECK_EQ(4 + ticks, 2 + 54 * 8);
    CHECK_EQ(a.channel_output(Apu::Dmc), 66);
    tick(a, 54 * 7);
    CHECK_EQ(a.channel_output(Apu::Dmc), 52);
    tick(a, 54 * 40);
    CHECK_EQ(a.channel_output(Apu::Dmc), 52);  // silence: holds
    a.write(0x4011, 0x85, 0);                  // direct load, 7 bits
    CHECK_EQ(a.channel_output(Apu::Dmc), 5);
  }
  {
    Apu a = fresh();  // clamps at both ends
    a.write(0x4010, 0x0F, 0);
    a.write(0x4011, 125, 0);
    a.write(0x4013, 0x00, 0);
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0xFF);
    tick(a, 54 * 20);
    CHECK_EQ(a.channel_output(Apu::Dmc), 127);
    a.write(0x4011, 126, 0);    // 126 + 2 would leave the 7-bit range: no step
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0xFF);
    tick(a, 54 * 20);
    CHECK_EQ(a.channel_output(Apu::Dmc), 126);
    a.write(0x4011, 3, 0);
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0x00);
    tick(a, 54 * 20);
    CHECK_EQ(a.channel_output(Apu::Dmc), 1);
  }
  {
    Apu a = fresh();  // IRQ at the end of a non-looping sample
    a.write(0x4010, 0x8F, 0);
    a.write(0x4013, 0x00, 0);
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0xAA);
    CHECK(a.dmc_irq());
    CHECK_EQ(a.peek_status() & 0x80, 0x80);
    CHECK_EQ(a.read_status() & 0x80, 0x80);  // reading $4015 does not clear it...
    CHECK(a.dmc_irq());
    a.write(0x4015, 0x00, 0);                // ...writing $4015 does
    CHECK(!a.dmc_irq());
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0xAA);
    CHECK(a.dmc_irq());
    a.write(0x4010, 0x0F, 0);                // so does disabling the IRQ
    CHECK(!a.dmc_irq());
  }
  {
    Apu a = fresh();  // looping: the reader restarts, no IRQ
    a.write(0x4010, 0xCF, 0);
    a.write(0x4012, 0x01, 0);  // $C040
    a.write(0x4013, 0x00, 0);
    a.write(0x4015, 0x10, 0);
    a.dmc_dma_complete(0x55);
    CHECK(!a.dmc_irq());
    // The buffer empties into the shifter: a reload DMA, due on the next put (odd) cycle.
    int t = 0;
    while (!a.dmc_dma_request() && t < 2000) {
      a.tick();
      ++t;
    }
    CHECK(t > 0 && t < 2000);
    CHECK_EQ(a.cycle_count() & 1, 1u);
    CHECK_EQ(a.dmc_dma_address(), 0xC040);
  }
  {
    Apu a = fresh();  // the address wraps from $FFFF to $8000; $4015 bit 4 clear stops it
    a.write(0x4010, 0x0F, 0);
    a.write(0x4012, 0xFF, 0);  // $FFC0
    a.write(0x4013, 0x04, 0);  // 65 bytes
    a.write(0x4015, 0x10, 0);
    for (int i = 0; i < 64; ++i) {
      CHECK_EQ(a.dmc_dma_address(), 0xFFC0 + i);
      a.dmc_dma_complete(0);
      tick(a, 54 * 8);
    }
    CHECK_EQ(a.dmc_dma_address(), 0x8000);
    CHECK_EQ(a.peek_status() & 0x10, 0x10);
    a.write(0x4015, 0x00, 0);
    CHECK_EQ(a.peek_status() & 0x10, 0);
    tick(a, 54 * 20);
    CHECK(!a.dmc_dma_request());
  }
  {
    // Through the CPU (nesdev wiki "DMA"): a load DMA (started by $4015) costs 3
    // cycles, every reload DMA (the buffer emptied) 4, whatever the cycle parity
    // of the code around it; the sample bytes come from the cartridge.
    // LDA #$0F STA $4010  LDA #$10 STA $4012 ($C400)  LDA #$01 STA $4013 (17 bytes)
    // LDA #$10 STA $4015  then NOPs in a loop
    for (int variant = 0; variant < 2; ++variant) {
      std::vector<u8> code = {0xA9, 0x0F, 0x8D, 0x10, 0x40, 0xA9, 0x10, 0x8D, 0x12, 0x40, 0xA9, 0x01, 0x8D,
                              0x13, 0x40, 0xA9, 0x10, 0x8D, 0x15, 0x40};
      if (variant) code.insert(code.begin(), {0xA5, 0x00});  // LDA $00 first: 3 cycles, flips the parity
      const u16 loop = static_cast<u16>(0x8000 + code.size());
      for (int i = 0; i < 16; ++i) code.push_back(0xEA);
      code.insert(code.end(), {0x4C, static_cast<u8>(loop & 0xFF), static_cast<u8>(loop >> 8)});
      std::vector<u8> sample(17, 0xFF);
      const auto rom = test::make_nrom(code, 0x8100, 0x8000, 0x8200, {{0x8400, sample}});
      Nes nes;
      std::string err;
      CHECK(nes.load(rom.data(), rom.size(), err));
      for (int i = 0; i < 8 + variant; ++i) nes.cpu().step();  // up to and including STA $4015
      std::vector<u64> stalls;
      for (int i = 0; i < 6000; ++i) {
        const u8 opcode = nes.bus().peek(nes.cpu().regs().pc);
        const u64 c = nes.bus().cycles();
        nes.cpu().step();
        const u64 extra = nes.bus().cycles() - c - (opcode == 0x4C ? 3 : 2);
        if (extra) stalls.push_back(extra);
      }
      CHECK_EQ(stalls.size(), 17u);
      if (!stalls.empty()) CHECK_EQ(stalls[0], 3u);
      bool reloads_are_4 = true;
      for (size_t i = 1; i < stalls.size(); ++i) reloads_are_4 &= stalls[i] == 4;
      CHECK(reloads_are_4);
      CHECK_EQ(nes.bus().peek(0x4015) & 0x10, 0);
      CHECK_EQ(nes.bus().apu().channel_output(Apu::Dmc), 126);  // all ones: climbs to the top
    }
  }

  // ===== mixer and output path =====
  {
    CHECK_EQ(Apu::mix(0, 0, 0, 0, 0), 0.0);
    CHECK(std::abs(Apu::mix(15, 15, 0, 0, 0) - 95.52 / (8128.0 / 30 + 100)) < 1e-12);
    CHECK(std::abs(Apu::mix(0, 0, 15, 15, 127) - 163.67 / (24329.0 / 202 + 100)) < 1e-12);
    CHECK(std::abs(Apu::mix(0, 0, 1, 0, 0) - 163.67 / (24329.0 / 3 + 100)) < 1e-12);   // triangle weight 3
    CHECK(std::abs(Apu::mix(0, 0, 0, 1, 0) - 163.67 / (24329.0 / 2 + 100)) < 1e-12);   // noise weight 2
    CHECK(Apu::mix(8, 8, 0, 0, 0) < 2 * Apu::mix(8, 0, 0, 0, 0));                       // nonlinear
  }
  {
    Apu a = fresh();  // silence -> 48000 zero frames per second
    const auto out = audio(a, 1.0);
    CHECK(std::abs(static_cast<double>(out.size()) - 48000) <= 2);
    CHECK(std::all_of(out.begin(), out.end(), [](double v) { return v == 0; }));
  }
  {
    Apu a = fresh();  // a 440 Hz square comes out at 440 Hz (period 253 -> 440.4 Hz)
    pulse1(a, 2, 253);
    const auto out = audio(a, 0.5);
    const double f = Apu::kCpuHz / (16 * 254);
    const double fundamental = amplitude_at(out, f, 48000);
    CHECK(fundamental > 0.05);
    CHECK(amplitude_at(out, 2 * f, 48000) < fundamental / 20);  // 50 % duty: no even harmonics
    CHECK(amplitude_at(out, 3 * f, 48000) > fundamental / 5);   // ... but a strong third
  }
  {
    Apu a = fresh();  // the console's high-pass filters remove a DC step
    audio(a, 0.01);
    a.write(0x4011, 127, 0);
    const auto out = audio(a, 0.3);
    CHECK(*std::max_element(out.begin(), out.begin() + 200) > 0.2);  // the step is heard ...
    CHECK(std::abs(out.back()) < 0.002);                              // ... then decays
  }
  {
    Nes nes;  // the Console interface passes the rate scale through
    auto rom = test::make_nrom({0x4C, 0x00, 0x80});
    std::string err;
    CHECK(nes.load(rom.data(), rom.size(), err));
    CHECK_EQ(nes.audio_sample_rate(), 48000);
    nes.set_audio_rate_scale(1.005);
    for (int i = 0; i < 60; ++i) nes.run_frame();
    std::vector<s16> buf(2 * 60000);
    const size_t got = nes.drain_audio(buf.data(), 60000);
    CHECK(got > 48000 * 1.003 && got < 48000 * 1.007);  // 60 frames ~ 0.998 s, x 1.005
  }
  // --- length counters: loading needs the channel enabled ---
  {
    Apu a;
    a.power_on();
    a.write(0x4003, 0x18, 0);  // channel disabled: ignored
    CHECK_EQ(a.peek_status() & 1, 0);
    a.write(0x4015, 0x0F, 0);
    a.write(0x4003, 0x18, 0);  // table[3] = 2
    a.write(0x4007, 0x18, 0);
    a.write(0x400B, 0x18, 0);
    a.write(0x400F, 0x18, 0);
    CHECK_EQ(a.peek_status() & 0x0F, 0x0F);
    a.write(0x4015, 0x05, 0);  // disabling clears the counter at once
    CHECK_EQ(a.peek_status() & 0x0F, 0x05);
    a.write(0x4015, 0x00, 0);
    CHECK_EQ(a.peek_status() & 0x0F, 0);
  }

  // --- half-frame clocks (cycles 14913 and 29829 in 4-step mode) ---
  {
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4003, 0x18, 0);  // length 2
    tick(a, 14912);
    CHECK_EQ(a.peek_status() & 1, 1);
    tick(a, 1);                // 14913: length 2 -> 1
    tick(a, 29828 - 14913);
    CHECK_EQ(a.peek_status() & 1, 1);
    tick(a, 1);                // 29829: length 1 -> 0
    CHECK_EQ(a.peek_status() & 1, 0);
  }
  {  // halt flag freezes the counter
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4000, 0x20, 0);  // halt
    a.write(0x4003, 0x18, 0);
    tick(a, 100000);
    CHECK_EQ(a.peek_status() & 1, 1);
  }
  {  // triangle halts through bit 7 of $4008
    Apu a;
    a.power_on();
    a.write(0x4015, 0x04, 0);
    a.write(0x4008, 0x80, 0);
    a.write(0x400B, 0x18, 0);
    tick(a, 100000);
    CHECK_EQ(a.peek_status() & 4, 4);
  }

  // --- frame IRQ: set on cycle 29828 of the 4-step sequence ---
  {
    Apu a;
    a.power_on();
    CHECK_EQ(ticks_until_irq(a, 40000), 29828);
    CHECK_EQ(a.peek_status() & 0x40, 0x40);
    CHECK_EQ(a.read_status() & 0x40, 0x40);  // reading clears it...
    CHECK(!a.frame_irq());
    tick(a, 1);                              // ...but it is re-set on 29829 and 29830
    CHECK(a.frame_irq());
    tick(a, 1);
    a.read_status();
    tick(a, 1);                              // sequence restarted: stays clear
    CHECK(!a.frame_irq());
  }

  // --- $4017: inhibit, 5-step mode, and the 3-vs-4 cycle write delay ---
  {
    Apu a;
    a.power_on();
    tick(a, 29830);
    CHECK(a.frame_irq());
    a.write(0x4017, 0x40, 0);  // inhibit clears the flag immediately...
    CHECK(!a.frame_irq());
    CHECK_EQ(ticks_until_irq(a, 100000), -1);  // ...and keeps it clear
  }
  {
    Apu a;
    a.power_on();
    a.write(0x4017, 0x80, 0);  // 5-step mode never raises the IRQ
    CHECK_EQ(ticks_until_irq(a, 100000), -1);
  }
  {
    Apu a, b;
    a.power_on();
    b.power_on();
    a.write(0x4017, 0x00, 100);  // even cycle: effective after 3 cycles
    b.write(0x4017, 0x00, 101);  // odd cycle: after 4
    CHECK_EQ(ticks_until_irq(a, 40000), 3 + 29828);
    CHECK_EQ(ticks_until_irq(b, 40000), 4 + 29828);
  }
  {  // 5-step mode clocks a half frame as soon as the write takes effect
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4003, 0x18, 0);  // length 2
    a.write(0x4017, 0x80, 100);
    tick(a, 3);                // write takes effect: immediate half-frame clock, length 2 -> 1
    tick(a, 14912);
    CHECK_EQ(a.peek_status() & 1, 1);  // one cycle before the next half-frame event
    tick(a, 1);                        // sequence cycle 14913: length 1 -> 0
    CHECK_EQ(a.peek_status() & 1, 0);
  }

  // --- save state round trip ---
  {
    Apu a;
    a.power_on();
    pulse1(a, 1, 300, 0x9A);
    a.write(0x4015, 0x1F, 0);
    a.write(0x4004, 0x4C, 0);
    a.write(0x4006, 0x77, 0);
    a.write(0x4007, 0x0A, 0);
    a.write(0x4008, 0x05, 0);
    a.write(0x400A, 0x55, 0);
    a.write(0x400B, 0x09, 0);
    a.write(0x400C, 0x07, 0);
    a.write(0x400E, 0x83, 0);
    a.write(0x400F, 0x18, 0);
    a.write(0x4010, 0x8E, 0);
    a.write(0x4011, 40, 0);
    a.write(0x4013, 0x02, 0);
    a.write(0x4015, 0x1F, 0);
    a.dmc_dma_complete(0x3C);
    tick(a, 12345);
    std::vector<u8> buf;
    {
      Archive ar(buf, Archive::Mode::Save);
      a.serialize(ar);
    }
    Apu b;
    b.power_on();
    Archive ar(buf, Archive::Mode::Load);
    b.serialize(ar);
    CHECK(ar.ok());
    CHECK_EQ(ar.remaining(), 0);
    bool same = true;
    for (int i = 0; i < 100000; ++i) {
      a.tick();
      b.tick();
      for (int ch = 0; ch < 5; ++ch)
        same &= a.channel_output(static_cast<Apu::Channel>(ch)) == b.channel_output(static_cast<Apu::Channel>(ch));
      same &= a.peek_status() == b.peek_status() && a.dmc_dma_request() == b.dmc_dma_request();
      if (a.dmc_dma_request()) {
        a.dmc_dma_complete(static_cast<u8>(i));
        b.dmc_dma_complete(static_cast<u8>(i));
      }
    }
    CHECK(same);
    CHECK_EQ(ticks_until_irq(a, 40000), ticks_until_irq(b, 40000));
  }
  return test_exit_code("apu_test");
}
