// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SA-1: starting it from the SNES, its arithmetic (multiply, divide,
// multiply-accumulate), the variable-length bit reader, BW-RAM through its
// windows and as a bitmap, DMA, both kinds of character conversion, the Super
// MMC, interrupts both ways, the timer, I-RAM write protection, and save
// states.
//
// The SNES CPU waits in a WRAM loop; the test drives the SA-1's registers
// through the A bus and lets time pass a frame at a time. The SA-1's program
// runs from ROM ($00:A000).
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

struct Board {
  std::unique_ptr<Snes> s = std::make_unique<Snes>();
  RomBuilder b;

  // `sa1`: the SA-1's program (at $00:A000); its IRQ handler at $00:A800.
  explicit Board(std::vector<u8> sa1 = {}, std::vector<u8> irq = {}, size_t rom_size = 0x20000) {
    b.rom.resize(rom_size, 0);
    b.rom[0x7FD5] = 0x23;  // SA-1 map
    b.rom[0x7FD6] = 0x35;  // SA-1 + RAM + battery
    b.rom[0x7FD8] = 0x04;  // 16 KiB of BW-RAM
    b.native();
    b.code({0xA9, 0x80, 0x8D, 0x00, 0x01, 0xA9, 0xFE, 0x8D, 0x01, 0x01, 0x4C, 0x00, 0x01});  // to BRA * at $0100
    for (size_t i = 0; i < sa1.size(); ++i) b.rom[0x2000 + i] = sa1[i];
    for (size_t i = 0; i < irq.size(); ++i) b.rom[0x2800 + i] = irq[i];
    const u8 data[] = {0xA5, 0x3C, 0xF0};  // $00:B000
    for (int i = 0; i < 3; ++i) b.rom[0x3000 + i] = data[i];
    std::string error;
    CHECK(s->load(b.rom, error));
    CHECK(s->sa1() != nullptr);
    CHECK(s->cartridge().sram().size() == 0x4000);
    std::fill(s->cartridge().sram().begin(), s->cartridge().sram().end(), u8(0));
    s->run_frame();
  }
  void w(u32 a, u8 v) { s->write_a(a, v); }
  u8 r(u32 a) { return s->read_a(a, 0xEE); }
  void start() {
    w(0x2229, 0xFF);  // SIWP: the SNES may write all of I-RAM
    w(0x2203, 0x00);  // CRV = $A000
    w(0x2204, 0xA0);
    w(0x2207, 0x00);  // CIV = $A800
    w(0x2208, 0xA8);
    w(0x2200, 0x00);  // out of reset
  }
  u8 iram(u32 i) { return s->sa1()->iram()[i]; }
  u8 bw(u32 i) { return s->cartridge().sram()[i]; }
};

// A little assembler for the SA-1's program (8-bit A).
struct Asm {
  std::vector<u8> o;
  Asm& raw(std::initializer_list<u8> b) {
    o.insert(o.end(), b);
    return *this;
  }
  Asm& sta(u16 a, u8 v) { return raw({0xA9, v, 0x8D, u8(a), u8(a >> 8)}); }
  Asm& stal(u32 a, u8 v) { return raw({0xA9, v, 0x8F, u8(a), u8(a >> 8), u8(a >> 16)}); }
  Asm& copy(u16 from, u16 to, int n) {
    for (int i = 0; i < n; ++i) raw({0xAD, u8(from + i), u8((from + i) >> 8), 0x8D, u8(to + i), u8((to + i) >> 8)});
    return *this;
  }
};

std::vector<u8> main_program() {
  Asm a;
  a.raw({0x78, 0x18, 0xFB, 0xE2, 0x30});  // SEI; native; 8-bit registers
  a.sta(0x222A, 0xFF);                    // CIWP: the SA-1 may write all of I-RAM
  a.sta(0x0010, 0x42);
  // -3 x 1000 = -3000
  a.sta(0x2250, 0x00).sta(0x2251, 0xFD).sta(0x2252, 0xFF).sta(0x2253, 0xE8).sta(0x2254, 0x03).copy(0x2306, 0x0020, 4);
  // -7 / 2: remainder 1, quotient -4
  a.sta(0x2250, 0x01).sta(0x2251, 0xF9).sta(0x2252, 0xFF).sta(0x2253, 0x02).sta(0x2254, 0x00).copy(0x2306, 0x0024, 4);
  // 7FFF x 7FFF, twice, accumulated
  a.sta(0x2250, 0x02).sta(0x2251, 0xFF).sta(0x2252, 0x7F);
  a.sta(0x2253, 0xFF).sta(0x2254, 0x7F).sta(0x2253, 0xFF).sta(0x2254, 0x7F).copy(0x2306, 0x0028, 5);
  // Variable-length bits from $00:B000 (A5 3C F0), 4 at a time, stepping on reads of $230D.
  a.sta(0x2258, 0x84).sta(0x2259, 0x00).sta(0x225A, 0xB0).sta(0x225B, 0x00);
  a.copy(0x230C, 0x0030, 2).copy(0x230C, 0x0032, 1);
  // The bitmap view: 4 bits per pixel, then 2.
  a.stal(0x600000, 0x03).stal(0x600001, 0x0A);
  a.sta(0x223F, 0x80);
  a.stal(0x600004, 0x01).stal(0x600005, 0x02).stal(0x600006, 0x03).stal(0x600007, 0x00);
  // BW-RAM block 1 at $6000; and the bitmap at $6000 (BMAP bit 7, 2 bpp: block 0's pixels 8-11 are byte 2).
  a.sta(0x2225, 0x01).sta(0x6000, 0x5A);
  a.sta(0x2225, 0x80).sta(0x6008, 0x03).sta(0x6009, 0x03);
  // DMA: 3 bytes of ROM ($00:B000) to I-RAM $0040.
  a.sta(0x2230, 0x80).sta(0x2232, 0x00).sta(0x2233, 0xB0).sta(0x2234, 0x00).sta(0x2238, 0x03).sta(0x2239, 0x00);
  a.sta(0x2235, 0x40).sta(0x2236, 0x00);
  // Character conversion type 2, 2 bpp, into I-RAM $0100: one row of pixels 1 2 3 0 1 2 3 0.
  a.sta(0x2231, 0x02).sta(0x2230, 0xA0).sta(0x2235, 0x00).sta(0x2236, 0x01);
  const u8 px[8] = {1, 2, 3, 0, 1, 2, 3, 0};
  for (int i = 0; i < 8; ++i) a.sta(u16(0x2240 + i), px[i]);
  a.sta(0x2230, 0x00);
  a.sta(0x2209, 0x05);                 // message 5 to the SNES
  a.sta(0x220A, 0x80);                 // CIE: IRQs from the SNES
  a.raw({0x58, 0x80, 0xFE});           // CLI; BRA *
  return a.o;
}

std::vector<u8> irq_handler() {
  Asm a;
  a.raw({0xEE, 0x50, 0x00});  // INC $0050
  a.sta(0x220B, 0xF0);        // CIC: clear them all
  a.sta(0x2209, 0x85);        // an IRQ to the SNES (message 5)
  a.raw({0x40});              // RTI
  return a.o;
}

}  // namespace

int main(int, char**) {
  {  // held in reset until the SNES lets it go
    Board g(main_program(), irq_handler());
    g.s->run_frame();
    CHECK(!g.s->sa1()->running());
    CHECK(g.iram(0x10) == 0x00);
    g.start();
    CHECK(g.s->sa1()->running());
    g.s->run_frame();
    CHECK(g.iram(0x10) == 0x42);
    CHECK(g.r(0x3010) == 0x42);     // (the SNES's view of I-RAM)
    CHECK(g.r(0x803010) == 0x42);
    CHECK((g.r(0x2300) & 0x0F) == 5);  // SFR: the message

    // Arithmetic.
    CHECK(g.iram(0x20) == 0x48 && g.iram(0x21) == 0xF4 && g.iram(0x22) == 0xFF && g.iram(0x23) == 0xFF);  // -3000
    CHECK(g.iram(0x24) == 0xFC && g.iram(0x25) == 0xFF && g.iram(0x26) == 0x01 && g.iram(0x27) == 0x00);  // -4 r 1
    const u64 mac = 2ull * 0x7FFF * 0x7FFF;
    for (int i = 0; i < 5; ++i) CHECK(g.iram(u32(0x28 + i)) == u8(mac >> (8 * i)));
    // Variable-length bits: A5, 3C, then (after 4 bits) CA.
    CHECK(g.iram(0x30) == 0xA5 && g.iram(0x31) == 0x3C && g.iram(0x32) == 0xCA);
    // The bitmap: 4 bpp (A3), then 2 bpp (pixels 1 2 3 0: 0x39); through $6000 too.
    CHECK(g.bw(0) == 0xA3);
    CHECK(g.bw(1) == 0x39);
    CHECK(g.bw(0x2000) == 0x5A);
    CHECK(g.bw(2) == 0x0F);
    CHECK(g.r(0x402000) == 0x5A);
    g.w(0x2224, 0x01);  // BMAPS: the SNES's $6000 shows block 1
    CHECK(g.r(0x006000) == 0x5A);
    // DMA.
    CHECK(g.iram(0x40) == 0xA5 && g.iram(0x41) == 0x3C && g.iram(0x42) == 0xF0);
    CHECK(g.iram(0x43) == 0x00);
    // Type 2 conversion: plane 0 = 10101010, plane 1 = 01100110.
    CHECK(g.iram(0x100) == 0xAA && g.iram(0x101) == 0x66);

    // SNES -> SA-1 IRQ; its handler answers with an IRQ to the SNES.
    CHECK(g.iram(0x50) == 0);
    g.w(0x2201, 0x80);  // SIE
    g.w(0x2200, 0x80);  // CCNT: IRQ to the SA-1
    g.s->run_frame();
    CHECK(g.iram(0x50) == 1);
    CHECK((g.r(0x2300) & 0x80) != 0);
    CHECK(g.s->sa1()->snes_irq());
    g.w(0x2202, 0x80);  // SIC
    CHECK((g.r(0x2300) & 0x80) == 0);
    CHECK(!g.s->sa1()->snes_irq());
    g.s->run_frame();
    CHECK(g.iram(0x50) == 1);  // (just once)

    // The timer: an IRQ on line 100, once a line-counted frame.
    g.w(0x220A, 0xC0);  // CIE: SNES and timer IRQs
    g.w(0x2214, 100);
    g.w(0x2215, 0);
    g.w(0x2211, 0);     // CTR
    g.w(0x2210, 0x02);  // TMC: V only
    g.s->run_frame();
    const u8 before = g.iram(0x50);
    for (int f = 0; f < 4; ++f) g.s->run_frame();
    const int fired = g.iram(0x50) - before;
    CHECK(fired >= 3 && fired <= 5);
    g.w(0x2210, 0x00);

    // I-RAM write protection on the SNES's side.
    g.w(0x2229, 0xFE);  // block 0 protected
    g.w(0x3005, 0x77);
    CHECK(g.iram(5) == 0x00);
    g.w(0x3105, 0x77);
    CHECK(g.iram(0x105) == 0x77);

    // Save states: the same afterwards.
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      g.s->serialize(ar);
    }
    Board h(main_program(), irq_handler());
    {
      Archive ar(state, Archive::Mode::Load);
      h.s->serialize(ar);
      CHECK(ar.ok());
    }
    g.w(0x2200, 0x80);
    h.w(0x2200, 0x80);
    g.s->run_frame();
    h.s->run_frame();
    CHECK(g.iram(0x50) == h.iram(0x50));
    CHECK(g.s->sa1()->clock() == h.s->sa1()->clock());
    CHECK(g.s->sa1()->core().regs().pc == h.s->sa1()->core().regs().pc);
  }

  {  // type 1 conversion: the SNES's DMA reads a 2-bpp bitmap as tiles
    Board g;
    auto& bw = g.s->cartridge().sram();
    bw[0] = 0x39;  // row 0: pixels 1 2 3 0 | 1 2 3 0 (one tile wide: 2 bytes a row)
    bw[1] = 0x39;
    bw[2] = 0xFF;  // row 1: all 3
    bw[3] = 0xFF;
    g.w(0x2229, 0xFF);
    g.w(0x2230, 0xB0);  // DCNT: DMA, conversion, type 1
    g.w(0x2231, 0x02);  // CDMA: 2 bpp, 1 tile wide
    g.w(0x2232, 0x00);
    g.w(0x2233, 0x00);
    g.w(0x2234, 0x00);
    g.w(0x2235, 0x00);
    g.w(0x2236, 0x02);  // DDA = $0200: begins
    CHECK((g.r(0x2300) & 0x20) != 0);  // SFR: the character DMA flag
    CHECK(g.r(0x400000) == 0xAA);
    CHECK(g.r(0x400001) == 0x66);
    CHECK(g.r(0x400002) == 0xFF && g.r(0x400003) == 0xFF);
    CHECK(g.iram(0x200) == 0xAA);
    g.w(0x2231, 0x82);  // the end
    CHECK(g.r(0x400000) == 0x39);
  }

  {  // the Super MMC
    Board g({}, {}, 0x400000);
    auto& rom = const_cast<std::vector<u8>&>(g.s->cartridge().rom());
    rom[0x100000] = 0x77;
    rom[0x300000] = 0x99;
    rom[0x000000] = 0x11;
    CHECK(g.r(0xC00000) == 0x11);  // C: the first MiB
    CHECK(g.r(0xF00000) == 0x99);  // F: the fourth
    CHECK(g.r(0x208000) == 0x77);  // D in the LoROM banks: the second
    g.w(0x2220, 0x01);             // C: the second MiB, not projected
    CHECK(g.r(0xC00000) == 0x77);
    CHECK(g.r(0x008000) == 0x11);
    g.w(0x2220, 0x81);             // projected
    CHECK(g.r(0x008000) == 0x77);
    g.w(0x2223, 0x00);             // F: the first
    CHECK(g.r(0xF00000) == 0x11);
    // The SNES's vectors, replaced by the SA-1's registers.
    const u8 nmi_lo = g.r(0x00FFEA);
    g.w(0x220C, 0x34);
    g.w(0x220D, 0x12);
    CHECK(g.r(0x00FFEA) == nmi_lo);
    g.w(0x2209, 0x10);  // SCNT: NMI vector from SNV
    CHECK(g.r(0x00FFEA) == 0x34 && g.r(0x00FFEB) == 0x12);
  }

  return test_exit_code("snes_sa1_test");
}
