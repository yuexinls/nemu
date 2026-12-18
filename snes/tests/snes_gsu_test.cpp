// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The Super FX beyond its instructions (PeterLemon's tests cover those): the
// delay slot, the cache and what it saves, LOOP, LINK/JMP, LJMP into RAM, the
// ROM buffer, PLOT and RPIX in the bitmap layouts, the IRQ, the CPU's view of
// ROM and RAM while the GSU has them, the clock speeds, and save states.
//
// The CPU waits in a WRAM loop; the test drives the GSU's registers through
// the A bus and lets time pass a frame at a time.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/snes.h"
#include "snes/tests/snes_rom_builder.h"

using namespace emu;
using namespace emu::snes;
using emu::snes::testing::RomBuilder;

namespace {

constexpr u32 kCode = 0x10000;  // ROM offset of the GSU programs: GSU $02:8000

struct Board {
  std::unique_ptr<Snes> s = std::make_unique<Snes>();
  RomBuilder b;

  // GSU code (bytes) at GSU $02:8000; extra ROM data at $03:8000 (offset 0x18000).
  explicit Board(std::vector<u8> gsu, std::vector<u8> data = {}) {
    b.rom[0x7FD6] = 0x15;  // Super FX + RAM + battery
    b.rom[0x7FBD] = 0x05;  // 32 KiB of game pak RAM
    b.native();
    // The CPU waits in WRAM ($0100: BRA *), out of the GSU's way.
    b.code({0xA9, 0x80, 0x8D, 0x00, 0x01, 0xA9, 0xFE, 0x8D, 0x01, 0x01, 0x4C, 0x00, 0x01});
    u32 at = kCode;
    for (u8 v : gsu) b.rom[at++] = v;
    at = 0x18000;
    for (u8 v : data) b.rom[at++] = v;
    std::string error;
    CHECK(s->load(b.rom, error));
    CHECK(s->gsu() != nullptr);
    std::fill(s->cartridge().sram().begin(), s->cartridge().sram().end(), u8(0));
    s->run_frame();  // (the CPU reaches its loop)
  }
  void w(u16 a, u8 v) { s->write_a(a, v); }
  u8 r(u16 a) { return s->read_a(a, 0xEE); }
  u16 reg(int n) { return u16(r(u16(0x3000 + 2 * n)) | r(u16(0x3001 + 2 * n)) << 8); }
  void set(int n, u16 v) {
    w(u16(0x3000 + 2 * n), u8(v));
    w(u16(0x3001 + 2 * n), u8(v >> 8));
  }
  // Start at $02:addr with ROM and RAM given to the GSU; wait for STOP.
  bool run(u16 addr = 0x8000, u8 scmr = 0x18, int frames = 2) {
    w(0x3037, 0x80);  // CFGR: IRQ masked
    w(0x3039, 0x01);  // 21 MHz
    w(0x3034, 0x02);  // PBR
    w(0x303A, scmr);
    set(15, addr);    // (the high byte starts it)
    for (int f = 0; f < frames && (r(0x3030) & 0x20); ++f) s->run_frame();
    return !(r(0x3030) & 0x20);
  }
  u8 ram(u32 i) { return s->cartridge().sram()[i]; }
};

}  // namespace

int main(int, char**) {
  {  // the delay slot: the byte after a branch runs before the target
    Board g({0xA1, 0x01,        // IBT R1,#1
             0x05, 0x02,        // BRA +2
             0xD1,              // INC R1   (delay slot: runs)
             0xD1,              // INC R1   (skipped)
             0x00, 0x01});      // STOP; NOP
    CHECK(g.run());
    CHECK_EQ(g.reg(1), 2);
    CHECK(g.r(0x3031) & 0x80);  // SFR's IRQ flag (set by STOP, even masked)...
    CHECK(!(g.r(0x3031) & 0x80));  // ...and cleared by reading it
    CHECK_EQ(g.reg(15), 0x8007);   // R15: past STOP, at its delay slot
    CHECK_EQ(g.r(0x303B), 4);      // VCR
  }
  {  // LOOP (R12 times to R13), LINK and JMP (a subroutine and back)
    std::vector<u8> code = {0xAC, 0x05,        // $8000 IBT R12,#5
                            0xFD, 0x05, 0x80,  // $8002 IWT R13,#$8005
                            0xD0,              // $8005 INC R0
                            0x3C,              // $8006 LOOP
                            0x01,              // $8007 NOP (its delay slot)
                            0x94,              // $8008 LINK #4: R11 = $8009 + 4
                            0xF9, 0x20, 0x80,  // $8009 IWT R9,#$8020
                            0x99,              // $800C JMP R9
                            0x01,              // $800D NOP (JMP's delay slot; also where R11 points)
                            0x00, 0x01};       // $800E STOP; NOP
    code.resize(0x20, 0x01);
    code.insert(code.end(), {0xD2, 0x9B, 0x01});  // $8020: INC R2; JMP R11; NOP
    Board l(code);
    CHECK(l.run());
    CHECK_EQ(l.reg(0), 5);
    CHECK_EQ(l.reg(12), 0);
    CHECK_EQ(l.reg(11), 0x800D);
    CHECK_EQ(l.reg(2), 1);  // the subroutine ran, and came back to STOP
  }
  {  // the ROM buffer: R14 starts a read from ROMBR:R14; GETB waits for it
    Board g({0xA0, 0x03,          // IBT R0,#3
             0x3F, 0xDF,          // ROMB (ROMBR = 3)
             0xFE, 0x05, 0x80,    // IWT R14,#$8005
             0x11, 0xEF,          // TO R1; GETB
             0x3D, 0xEF,          // ALT1 GETBH: R0 = buffer << 8 | R0's low byte
             0x3F, 0xEF,          // ALT3 GETBS (TO R0 by default): sign-extended
             0x00, 0x01},
            {0, 0, 0, 0, 0, 0x9C});  // $03:8005 = $9C
    CHECK(g.run());
    CHECK_EQ(g.reg(1), 0x9C);
    CHECK_EQ(g.reg(0), 0xFF9C);
    CHECK_EQ(g.r(0x3036), 3);
  }
  {  // the cache: a second run of the same code from the cache is much quicker
    Board g({0x02,                    // CACHE (CBR = $8000)
             0xA0, 0x00,              // IBT R0,#0
             0xAC, 0x40,              // IBT R12,#64
             0xFD, 0x08, 0x80,        // IWT R13,#$8008
             0xD0, 0x3C, 0x01,        // $8008: INC R0; LOOP; NOP
             0x00, 0x01});
    Gsu& gsu = *g.s->gsu();
    g.w(0x3037, 0x80);
    g.w(0x3039, 0x01);
    g.w(0x3034, 0x02);
    g.w(0x303A, 0x18);
    const u64 t0 = gsu.clock();
    g.set(15, 0x8000);
    gsu.run_until(t0 + 100000);
    CHECK(!gsu.go());
    CHECK_EQ(gsu.reg(0), 64);
    CHECK_EQ(g.r(0x303E) | g.r(0x303F) << 8, 0x8000);  // CBR
    // Run again, warm: from the cache, 1 clock a byte at 21 MHz (the loop: 3 bytes x 64).
    const u64 t1 = gsu.clock();
    g.set(15, 0x8000);
    u64 t = t1;
    while (gsu.go() && t < t1 + 100000) gsu.run_until(t += 8);
    const u64 warm = gsu.clock() - t1;
    std::printf("cached loop of 64: %llu master clocks\n", static_cast<unsigned long long>(warm));
    CHECK(warm < 64 * 3 * 2 + 100);  // (about 1 a byte, plus the run's start)
    // The SNES sees the cache at $3100: the code from CBR.
    CHECK_EQ(g.r(0x3100), 0x02);
    CHECK_EQ(g.r(0x3108), 0xD0);
  }
  {  // 10.7 MHz: the same program takes about twice as long
    Board g({0xA0, 0x00, 0xAC, 0x40, 0xFD, 0x06, 0x80, 0xD0, 0x3C, 0x01, 0x00, 0x01});
    Gsu& gsu = *g.s->gsu();
    auto timed = [&](u8 clsr) {
      g.w(0x3039, clsr);
      g.w(0x3034, 0x02);
      g.w(0x303A, 0x18);
      g.w(0x3037, 0x80);
      const u64 t0 = gsu.clock();
      g.set(15, 0x8000);
      u64 t = t0;
      while (gsu.go()) gsu.run_until(t += 8);
      return gsu.clock() - t0;
    };
    const u64 fast = timed(1), slow = timed(0);
    std::printf("64-loop from ROM: %llu clocks at 21 MHz, %llu at 10.7 MHz\n", static_cast<unsigned long long>(fast),
                static_cast<unsigned long long>(slow));
    CHECK(slow > fast);
  }
  {  // PLOT and RPIX: 4 bpp, 128 lines high; then the OBJ layout
    Board g({0xA0, 0x05,            // IBT R0,#5
             0x4E,                  // COLOR (5)
             0xA1, 0x09,            // IBT R1,#9
             0xA2, 0x03,            // IBT R2,#3
             0x4C,                  // PLOT (R1 becomes 10)
             0xA1, 0x09,            // IBT R1,#9
             0x13, 0x3D, 0x4C,      // TO R3; ALT1 RPIX
             0x00, 0x01});
    CHECK(g.run(0x8000, 0x18 | 0x01));  // RON, RAN, 4 bpp, 128 high
    // Tile (9/8)*16 + 3/8 = 16, row 3: bytes 16*32 + 6, +1, +16, +17; bit 0x40.
    CHECK_EQ(g.ram(512 + 6), 0x40);
    CHECK_EQ(g.ram(512 + 7), 0x00);
    CHECK_EQ(g.ram(512 + 22), 0x40);
    CHECK_EQ(g.ram(512 + 23), 0x00);
    CHECK_EQ(g.reg(3), 5);
    CHECK_EQ(g.reg(1), 9);
    // Colour 0 is not plotted (transparent) unless POR bit 0.
    Board t({0xA0, 0x00, 0x4E, 0xA1, 0x09, 0xA2, 0x03, 0x4C, 0x00, 0x01});
    t.s->cartridge().sram()[512 + 6] = 0x40;
    t.s->cartridge().sram()[512 + 7] = 0x40;
    CHECK(t.run(0x8000, 0x18 | 0x01));
    CHECK_EQ(t.ram(512 + 6), 0x40);
    CHECK_EQ(t.ram(512 + 7), 0x40);
    CHECK_EQ(t.reg(1), 10);  // (R1 still advances)
    // The OBJ layout (SCMR height 3): 16x16 tiles in 128x128 quarters.
    Board o({0xA0, 0x01, 0x4E, 0xA1, 0x82, 0xA2, 0x81, 0x4C, 0x00, 0x01});
    CHECK(o.run(0x8000, 0x18 | 0x24));  // 2 bpp, OBJ mode
    // cn = (0x80 << 2) + (0x80 << 1) + 0 + 0 = 768; 2 bpp: 16 bytes a tile; row 1: +2; bit 0x20.
    CHECK_EQ(o.ram(768 * 16 + 2), 0x20);
  }
  {  // LJMP into the game pak RAM (bank $70), running code from there
    Board j({0xF0, 0x00, 0x10,    // IWT R0,#$1000 (the target, as Sreg)
             0xA8, 0x70,          // IBT R8,#$70 (the bank)
             0x3D, 0x98,          // ALT1 LJMP R8: PBR = $70, R15 = R0
             0x01});              // delay slot
    std::vector<u8>& ram = j.s->cartridge().sram();
    ram[0x1000] = 0xA5;  // IBT R5,#$42
    ram[0x1001] = 0x42;
    ram[0x1002] = 0x00;  // STOP
    ram[0x1003] = 0x01;
    CHECK(j.run());
    CHECK_EQ(j.reg(5), 0x42);
    CHECK_EQ(j.r(0x3034), 0x70);  // PBR
  }
  {  // the IRQ reaches the CPU when CFGR does not mask it; reading SFR's high byte clears it
    Board g({0x00, 0x01});
    g.w(0x3037, 0x00);
    g.w(0x3039, 0x01);
    g.w(0x3034, 0x02);
    g.w(0x303A, 0x18);
    g.set(15, 0x8000);
    g.s->run_frame();
    CHECK(g.s->gsu()->irq());
    g.r(0x3031);
    CHECK(!g.s->gsu()->irq());
  }
  {  // what the CPU sees while the GSU runs with ROM and RAM
    Board g({0x05, 0xFE, 0x01});  // BRA -2 (forever)
    g.s->cartridge().sram()[0x10] = 0x77;
    g.w(0x3037, 0x80);
    g.w(0x3034, 0x02);
    g.w(0x303A, 0x18);
    g.set(15, 0x8000);
    g.s->run_frame();
    CHECK(g.r(0x3030) & 0x20);  // running
    CHECK_EQ(g.s->read_a(0x00FFEA, 0xEE), 0x08);  // the pattern: NMI -> $0108
    CHECK_EQ(g.s->read_a(0x00FFEB, 0xEE), 0x01);
    CHECK_EQ(g.s->read_a(0x700010, 0xEE), 0xEE);  // RAM: open bus
    g.w(0x303A, 0x00);  // ROM and RAM back to the CPU (the GSU waits)
    CHECK_EQ(g.s->read_a(0x700010, 0xEE), 0x77);
    CHECK_EQ(g.s->read_a(0x006010, 0xEE), 0x77);  // (the first 8 KiB also at $6000)
    CHECK_EQ(g.s->read_a(0x028000, 0xEE), 0x05);  // ROM
    g.w(0x3030, 0x00);  // stopped from outside
    CHECK(!(g.r(0x3030) & 0x20));
  }
  {  // save states: a run stopped half way finishes the same after a load
    Board g({0xA0, 0x00, 0xFC, 0xFF, 0x00, 0xFD, 0x08, 0x80, 0xD0, 0x3C, 0x01, 0x00, 0x01});  // 255 times
    g.w(0x3037, 0x80);
    g.w(0x3039, 0x00);
    g.w(0x3034, 0x02);
    g.w(0x303A, 0x18);
    g.set(15, 0x8000);
    Gsu& gsu = *g.s->gsu();
    gsu.run_until(gsu.clock() + 600);
    CHECK(gsu.go());
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      g.s->serialize(ar);
    }
    Board h({});
    std::string error;
    CHECK(h.s->load(g.b.rom, error));
    {
      Archive ar(state, Archive::Mode::Load);
      h.s->serialize(ar);
      CHECK(ar.ok());
    }
    g.s->run_frame();
    h.s->run_frame();
    CHECK(!g.s->gsu()->go() && !h.s->gsu()->go());
    CHECK_EQ(h.s->gsu()->reg(0), 255);
    CHECK_EQ(g.s->gsu()->clock(), h.s->gsu()->clock());
  }
  return test_exit_code("snes_gsu_test");
}
