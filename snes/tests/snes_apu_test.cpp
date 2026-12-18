// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The S-SMP and its link to the main CPU: the boot ROM's upload protocol end
// to end (so the ROM's 64 bytes are right), the APU's clock against the CPU's,
// the timers (rates, targets, clear on read, TEST's gate), CONTROL's port
// clears, and when each side sees the other's port writes.
#include <chrono>
#include <cstdio>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {

// A LoROM whose CPU just loops (BRA *): time passes while the test, playing
// the main CPU, talks to the APU through the ports.
std::vector<u8> looping_rom() {
  std::vector<u8> rom(0x20000, 0);
  rom[0x7FD5] = 0x20;
  rom[0x7FFC] = 0x00;
  rom[0x7FFD] = 0x80;
  rom[0x0000] = 0x80;  // BRA *
  rom[0x0001] = 0xFE;
  return rom;
}

// Runs the CPU until `done`; false if it takes more than ~2 frames' worth.
template <class F>
bool run_until(Snes& s, F done) {
  for (int i = 0; i < 200000; ++i) {
    if (done()) return true;
    s.cpu().core().step();
  }
  return done();
}

}  // namespace

int main() {
  {  // The boot ROM: $AA $BB, then an upload through the ports, then the program runs
    Snes s;
    std::string error;
    CHECK(s.load(looping_rom(), error));
    auto port = [&](int p) { return s.read_b(u8(0x40 + p), 0); };
    auto out = [&](int p, u8 v) { s.write_b(u8(0x40 + p), v); };
    CHECK(run_until(s, [&] { return port(0) == 0xAA && port(1) == 0xBB; }));
    // A block for $0200: MOV A,#$5A; MOV $F7,A; BRA *
    const u8 program[] = {0xE8, 0x5A, 0xC4, 0xF7, 0x2F, 0xFE};
    out(2, 0x00);
    out(3, 0x02);
    out(1, 0x01);
    out(0, 0xCC);
    CHECK(run_until(s, [&] { return port(0) == 0xCC; }));
    for (int i = 0; i < int(sizeof program); ++i) {
      out(1, program[i]);
      out(0, u8(i));
      CHECK(run_until(s, [&] { return port(0) == u8(i); }));
    }
    for (int i = 0; i < int(sizeof program); ++i) CHECK(s.apu().ram()[0x200 + i] == program[i]);
    // Run it: entry $0200, port 1 = 0, port 0 = the last index + 2.
    out(2, 0x00);
    out(3, 0x02);
    out(1, 0x00);
    out(0, u8(sizeof program + 1));
    CHECK(run_until(s, [&] { return port(3) == 0x5A; }));
    CHECK(s.apu().core().regs().pc >= 0x0204 && s.apu().core().regs().pc <= 0x0206);
  }

  {  // The APU's clock: a frame of the CPU's time is a frame of the APU's (24.607 MHz)
    Snes s;
    std::string error;
    CHECK(s.load(looping_rom(), error));
    s.run_frame();
    const u64 c0 = s.apu().clock(), m0 = s.cpu().clock();
    for (int i = 0; i < 10; ++i) s.run_frame();
    const double cpu_secs = double(s.cpu().clock() - m0) / Cpu::master_clock_hz(Region::Ntsc);
    const double apu_secs = double(s.apu().clock() - c0) / Apu::kClockHz;
    std::printf("10 frames: CPU %.6f s, APU %.6f s\n", cpu_secs, apu_secs);
    CHECK(apu_secs > cpu_secs - 20e-6 && apu_secs < cpu_secs + 20e-6);  // (a catch-up's overshoot)
  }

  {  // Timers: T0 at 8 kHz / target, T2 at 64 kHz / target; counters clear on read; TEST stops them
    Apu apu;
    apu.power(Region::Ntsc);
    // MOV $FA,#2; MOV $FC,#8; MOV $F1,#$05 (T0 + T2 on, boot ROM off); BRA *
    const u8 program[] = {0x8F, 0x02, 0xFA, 0x8F, 0x08, 0xFC, 0x8F, 0x05, 0xF1, 0x2F, 0xFE};
    for (size_t i = 0; i < sizeof program; ++i) apu.ram()[0x200 + i] = program[i];
    apu.core().regs().pc = 0x0200;
    while (apu.core().regs().pc != 0x0209) apu.core().step();
    const u64 start = apu.clock();
    while (apu.clock() < start + 61440) apu.core().step();  // 20 ms
    const u8 t0 = apu.read(0x00FD), t1 = apu.read(0x00FE), t2 = apu.read(0x00FF);
    std::printf("timers after 61440 APU clocks: T0=%d T1=%d T2=%d\n", t0, t1, t2);
    CHECK(t0 == 9 || t0 == 10);  // 8 kHz / 2: one every 6144 clocks
    CHECK(t1 == 0);              // not enabled
    CHECK(t2 == 3 || t2 == 4);   // 64 kHz / 8: 20 in 4 bits
    CHECK(apu.read(0x00FD) == 0);  // read clears
    apu.write(0x00F0, 0x0B);       // TEST: timers disabled
    const u64 s2 = apu.clock();
    while (apu.clock() < s2 + 61440) apu.core().step();
    CHECK(apu.read(0x00FD) == 0);
  }

  {  // CONTROL bit 4 clears what the APU sees on ports 0-1
    Apu apu;
    apu.power(Region::Ntsc);
    apu.cpu_write(0, 0x12, 0);
    apu.cpu_write(2, 0x34, 0);
    CHECK(apu.read(0x00F4) == 0x12 && apu.read(0x00F6) == 0x34);
    apu.write(0x00F1, 0x10);
    CHECK(apu.read(0x00F4) == 0x00 && apu.read(0x00F6) == 0x34);
  }

  {  // Port timing: a CPU write is seen by the APU from the CPU's moment on, not before
    Apu apu;
    apu.power(Region::Ntsc);
    // loop: MOV A,$F4; MOV $10,A; BRA loop
    const u8 program[] = {0xE4, 0xF4, 0xC4, 0x10, 0x2F, 0xFA};
    for (size_t i = 0; i < sizeof program; ++i) apu.ram()[0x200 + i] = program[i];
    apu.write(0x00F1, 0x00);  // (boot ROM off)
    apu.core().regs().pc = 0x0200;
    apu.catch_up(10000);
    apu.cpu_write(0, 0x77, 20000);
    apu.catch_up(19500);  // (the APU overshoots by at most an instruction: ~150 master clocks)
    CHECK(apu.ram()[0x10] == 0x00);
    apu.catch_up(21000);
    CHECK(apu.ram()[0x10] == 0x77);
  }

  {  // Speed (reported): frames per second with the APU running its boot ROM
    Snes s;
    std::string error;
    CHECK(s.load(looping_rom(), error));
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 300; ++i) s.run_frame();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("CPU + APU: %.0f frames/s (%.0fx real time)\n", 300 / secs, 300 / secs / 60);
  }

  return test_exit_code("snes_apu_test");
}
