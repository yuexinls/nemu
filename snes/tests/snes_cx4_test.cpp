// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The CX4 (HG51B169): a program in the cartridge's ROM, started by the SNES
// through $7F49-$7F4F, fetched into the cache and run: loads, shifts, OR,
// ADD with A shifted, the multiplier, the data ROM, the data RAM through
// DPR, CMP and SKIP, a call and return, a far jump to another page, the bus
// port (a ROM read through MAR/MDR and WAIT), HALT with its IRQ, the
// registers seen from the SNES, DMA, the SNES's ROM reads while the chip has
// the bus (open bus; the vectors from $7F60), the RAM and I/O mirrors,
// the status register, and save states. (A synthetic data ROM: the test
// needs no cx4.rom.)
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
  explicit Board(const std::vector<u16>& program, const std::vector<u16>& page1 = {}) {
    b.rom.resize(0x40000, 0);
    b.rom[0x7FD5] = 0x20;
    b.rom[0x7FD6] = 0xF3;  // custom chip
    b.rom[0x7FBF] = 0x10;  // ... the CX4
    b.native();
    // Wait in WRAM ($0100: BRA *), as the CX4 games do: while the chip has the bus the SNES reads open bus from ROM.
    b.code({0xA9, 0x80, 0x8D, 0x00, 0x01, 0xA9, 0xFE, 0x8D, 0x01, 0x01, 0x4C, 0x00, 0x01});
    for (size_t i = 0; i < program.size(); ++i) {  // at $00:A000 (cache base), page 0
      b.rom[0x2000 + 2 * i] = u8(program[i]);
      b.rom[0x2000 + 2 * i + 1] = u8(program[i] >> 8);
    }
    for (size_t i = 0; i < page1.size(); ++i) {  // page 1 = base + 512
      b.rom[0x2200 + 2 * i] = u8(page1[i]);
      b.rom[0x2200 + 2 * i + 1] = u8(page1[i] >> 8);
    }
    const u8 data[] = {0x5A, 0xC3, 0x99, 0x11};  // $00:B000
    for (int i = 0; i < 4; ++i) b.rom[0x3000 + i] = data[i];
    std::vector<u8> fw(3072, 0);
    for (u32 n = 0; n < 1024; ++n) {  // data ROM word n = n * 0x010101 (synthetic)
      const u32 v = (n * 0x010101) & 0xFFFFFF;
      fw[3 * n] = u8(v);
      fw[3 * n + 1] = u8(v >> 8);
      fw[3 * n + 2] = u8(v >> 16);
    }
    s->set_dsp_firmware(fw);
    std::string error;
    CHECK(s->load(b.rom, error));
    CHECK(s->cx4() != nullptr);
    s->run_frame();
  }
  void w(u32 a, u8 v) { s->write_a(a, v); }
  u8 r(u32 a) { return s->read_a(a, 0xEE); }
  void start() {
    w(0x7F49, 0x00);  // cache base $00:A000
    w(0x7F4A, 0xA0);
    w(0x7F4B, 0x00);
    w(0x7F4D, 0x00);  // program bank 0
    w(0x7F4E, 0x00);
    w(0x7F4F, 0x00);  // pc 0: go
  }
  u32 gpr(int n) {  // as the SNES sees it ($7F80 + 3n)
    return u32(r(u32(0x7F80 + 3 * n))) | u32(r(u32(0x7F81 + 3 * n))) << 8 | u32(r(u32(0x7F82 + 3 * n))) << 16;
  }
};

std::vector<u16> main_program() {
  std::vector<u16> p = {
      0x6412,  // LD A, #$12
      0xDC08,  // SHL A, #8          -> $1200
      0xBC34,  // OR A, #$34         -> $1234
      0xE060,  // ST r0, A
      0x8501,  // ADD A<<1, #1       -> $2469
      0xE061,  // ST r1, A
      0x6405,  // LD A, #5
      0x9CFD,  // MUL #253           -> 1265
      0x6002,  // LD A, mul.low
      0xE062,  // ST r2, A
      0x7403,  // RDROM #3           -> $030303
      0x6008,  // LD A, rom
      0xE063,  // ST r3, A
      0x6410,  // LD A, #$10
      0xE01C,  // ST DPR, A
      0x64AB,  // LD A, #$AB
      0xE00C,  // ST RAM, A
      0xEC02,  // WRRAM byte 0, DPR+2  (data RAM $012 = $AB)
      0x6D02,  // RDRAM byte 1, DPR+2  (RAM = $ABAB)
      0x600C,  // LD A, ram
      0xE064,  // ST r4, A
      0x6400,  // LD A, #0
      0x5400,  // CMP A, #0          (Z set)
      0x2601,  // SKIP Z (if set): the next is skipped
      0x6499,  // LD A, #$99         (skipped)
      0xE065,  // ST r5, A           (0)
      0x2840,  // JSR $40
      0xE067,  // ST r7, A           ($77, from the subroutine)
      0x64B0,  // LD A, #$B0
      0xDC08,  // SHL A, #8          -> $B000
      0xE013,  // ST MAR, A
      0x602E,  // LD A, (start a ROM read at MAR)
      0x1C00,  // WAIT
      0x6003,  // LD A, MDR          ($5A)
      0xE066,  // ST r6, A
      0x7C00,  // LD PL, #0
      0x7D00,  // LD PH, #0          (P = 0: the same bank)
      0x6401,  // LD A, #1
      0xE028,  // ST P, A            (P = 1)
      0x0A10,  // JMP far $10        (page 1, at $00:A200)
  };
  p.resize(0x40, 0x0000);
  p.push_back(0x6477);  // $40: LD A, #$77
  p.push_back(0x3C00);  //      RTS
  return p;
}

std::vector<u16> page1_program() {
  std::vector<u16> p(0x10, 0x0000);
  p.push_back(0x6442);  // $10: LD A, #$42
  p.push_back(0xE068);  //      ST r8, A
  p.push_back(0xFC00);  //      HALT
  return p;
}

}  // namespace

int main(int, char**) {
  {
    Board g(main_program(), page1_program());
    CHECK(g.s->cx4()->halted());
    g.start();
    g.s->run_frame();
    CHECK(g.s->cx4()->halted());
    CHECK(g.gpr(0) == 0x1234);
    CHECK(g.gpr(1) == 0x2469);
    CHECK(g.gpr(2) == 1265);
    CHECK(g.gpr(3) == 0x030303);
    CHECK(g.s->cx4()->data_ram()[0x12] == 0xAB);
    CHECK(g.gpr(4) == 0xABAB);
    CHECK(g.gpr(5) == 0);
    CHECK(g.gpr(7) == 0x77);
    CHECK(g.gpr(6) == 0x5A);
    CHECK(g.gpr(8) == 0x42);  // (the far jump: page 1)
    // HALT raised the IRQ (enabled: $7F51 = 0); status bit 1; $7F5E clears it.
    CHECK(g.s->cx4()->irq());
    CHECK((g.r(0x7F5E) & 0x02) != 0);
    CHECK((g.r(0x7F5E) & 0xC0) == 0);  // (not running, not busy)
    g.w(0x7F5E, 0);  // clears the flag; the line stays (until $7F51 = 1)
    CHECK((g.r(0x7F5E) & 0x02) == 0);
    CHECK(g.s->cx4()->irq());
    // The SNES writes a register and the data RAM.
    g.w(0x7F83, 0x11);
    CHECK(g.s->cx4()->gpr(1) == 0x2411);
    g.w(0x6BFF, 0x66);
    CHECK(g.s->cx4()->data_ram()[0xBFF] == 0x66);
    CHECK(g.r(0x806BFF) == 0x66);
    // The data RAM is mirrored at $7000, the I/O at $6C00.
    CHECK(g.r(0x7BFF) == 0x66);
    CHECK(g.r(0x6F80) == g.r(0x7F80));
    // With $7F51 = 1, no IRQ at HALT.
    g.w(0x7F51, 1);
    g.start();
    g.s->run_frame();
    CHECK(g.s->cx4()->halted() && !g.s->cx4()->irq());
    g.w(0x7F51, 0);

    // DMA: 4 bytes of ROM ($00:B000) to the data RAM ($00:6100).
    g.w(0x7F40, 0x00);
    g.w(0x7F41, 0xB0);
    g.w(0x7F42, 0x00);
    g.w(0x7F43, 0x04);
    g.w(0x7F44, 0x00);
    g.w(0x7F45, 0x00);
    g.w(0x7F46, 0x61);
    g.w(0x7F47, 0x00);  // starts
    g.s->run_frame();
    auto& dram = g.s->cx4()->data_ram();
    CHECK(dram[0x100] == 0x5A && dram[0x101] == 0xC3 && dram[0x102] == 0x99 && dram[0x103] == 0x11);
    // While the chip has the bus (a long DMA), the SNES's vectors come from $7F60-$7F7F.
    g.w(0x7F6A, 0x34);
    g.w(0x7F6B, 0x12);
    const u8 rom_vector = g.b.rom[0x7FEA];
    g.w(0x7F43, 0x00);
    g.w(0x7F44, 0x08);  // 2 KiB
    g.w(0x7F47, 0x00);
    CHECK((g.r(0x7F5E) & 0x80) != 0);  // busy
    CHECK(g.r(0x00FFEA) == 0x34 && g.r(0x00FFEB) == 0x12);
    CHECK(g.r(0x00B000) == 0xEE);  // (other ROM: open bus meanwhile)
    g.s->run_frame();
    CHECK((g.r(0x7F5E) & 0x80) == 0);
    CHECK(g.r(0x00FFEA) == rom_vector);
    CHECK(g.r(0x00B000) == 0x5A);

    // Save states: a run stopped half-way, finished on a fresh board.
    g.start();
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      g.s->serialize(ar);
    }
    Board h(main_program(), page1_program());
    {
      Archive ar(state, Archive::Mode::Load);
      h.s->serialize(ar);
      CHECK(ar.ok());
    }
    h.s->run_frame();
    CHECK(h.s->cx4()->halted() && h.gpr(8) == 0x42 && h.gpr(6) == 0x5A);
  }

  {  // Without the data ROM, the game is refused with the file's name.
    RomBuilder b;
    b.rom[0x7FD5] = 0x20;
    b.rom[0x7FD6] = 0xF3;
    b.rom[0x7FBF] = 0x10;
    Snes s;
    std::string error;
    CHECK(!s.load(b.rom, error));
    CHECK(error.find("cx4.rom") != std::string::npos);
  }
  return test_exit_code("snes_cx4_test");
}
