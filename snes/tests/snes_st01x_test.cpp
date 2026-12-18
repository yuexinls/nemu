// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The ST010/ST011 boards (uPD96050). Always: a program of its own that uses
// what the uPD7725 has not (HJMP into the upper 8K words with bank bits,
// LJMP back, HCALL and return, data RAM beyond 256 words), the SNES's access
// to the data RAM at $68-$6F and the DR handshake at $60, the data RAM kept
// through a reset, the battery region. With the player's firmware (paths as
// arguments): ST010's multiply command (the result as its multiplier gives
// it: the product shifted left once, as bsnes) and ST011 reaching its
// command loop.
//
//   snes_st01x_test [st010.rom [st011.rom]]
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/snes.h"
#include "snes/core/snes_console.h"
#include "snes/tests/snes_rom_builder.h"

using namespace emu;
using namespace emu::snes;
using emu::snes::testing::RomBuilder;

namespace {

u32 ld(u16 id, int dst) { return 3u << 22 | u32(id) << 6 | u32(dst); }
u32 jp(int brch, u16 na, int bank = 0) { return 2u << 22 | u32(brch) << 13 | u32(na & 0x7FF) << 2 | u32(bank & 3); }
u32 mov(int src, int dst) { return u32(src) << 4 | u32(dst); }
constexpr u32 kRt = 1u << 22;  // (RT with a NOP)

RomBuilder cart(const char* title) {
  RomBuilder b;
  b.rom[0x7FD5] = 0x30;
  b.rom[0x7FD6] = 0xF6;  // custom chip, RAM, battery
  b.rom[0x7FBF] = 0x01;  // ST010/ST011
  for (int i = 0; title[i] && i < 21; ++i) b.rom[0x7FC0 + i] = u8(title[i]);
  b.native();
  b.code({0xA9, 0x80, 0x8D, 0x00, 0x01, 0xA9, 0xFE, 0x8D, 0x01, 0x01, 0x4C, 0x00, 0x01});  // wait in WRAM
  return b;
}

std::vector<u8> read_file(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

}  // namespace

int main(int argc, char** argv) {
  {  // a program of its own
    std::vector<u32> prog(16384, 0);
    prog[0x0000] = ld(0x1234, 1);         // A = $1234
    prog[0x0001] = jp(0x101, 0x005, 1);   // HJMP: $2000 | 1 << 11 | 5 = $2805
    prog[0x2805] = ld(0x0100, 4);         // DP = $100 (beyond the uPD7725's 256 words)
    prog[0x2806] = mov(1, 15);            // RAM[DP] = A
    prog[0x2807] = jp(0x100, 0x010);      // LJMP $0010
    prog[0x0010] = ld(0x5A5A, 6);         // DR = $5A5A (RQM: for the SNES)
    prog[0x0011] = jp(0x0BE, 0x011);      // JRQM: wait for the SNES to take it
    prog[0x0012] = jp(0x141, 0x020, 2);   // HCALL $2000 | 2 << 11 | $20 = $3020
    prog[0x0013] = ld(0x0102, 4);
    prog[0x0014] = ld(0x7777, 15);        // RAM[$102] = $7777 (after the return)
    prog[0x0015] = jp(0x100, 0x015);      // stay
    prog[0x3020] = ld(0x0101, 4);
    prog[0x3021] = ld(0xBEEF, 15);        // RAM[$101] = $BEEF
    prog[0x3022] = kRt;
    std::vector<u8> fw(Upd7725::kFirmwareSize96050, 0);
    for (size_t i = 0; i < prog.size(); ++i) {
      fw[i * 3] = u8(prog[i]);
      fw[i * 3 + 1] = u8(prog[i] >> 8);
      fw[i * 3 + 2] = u8(prog[i] >> 16);
    }
    RomBuilder b = cart("F1 ROC II");
    Snes s;
    s.set_dsp_firmware(fw);
    std::string error;
    CHECK(s.load(b.rom, error));
    CHECK(s.dsp_chip() != nullptr && s.dsp_chip()->is_upd96050());
    s.run_frame();
    CHECK(s.read_a(0x680200, 0) == 0x34 && s.read_a(0x680201, 0) == 0x12);  // word $100, from the SNES
    CHECK(s.dsp_chip()->pc() == 0x0011);                                    // waiting
    CHECK((s.read_a(0x600001, 0) & 0x80) != 0);                             // SR: RQM
    CHECK(s.read_a(0x600000, 0) == 0x5A && s.read_a(0x600000, 0) == 0x5A);  // DR, both bytes
    s.run_frame();
    CHECK(s.read_a(0x680202, 0) == 0xEF && s.read_a(0x680203, 0) == 0xBE);  // the call ran
    CHECK(s.read_a(0x680204, 0) == 0x77 && s.read_a(0xE80205, 0) == 0x77);  // and returned ($E8: a mirror)
    CHECK(s.dsp_chip()->pc() == 0x0015);
    // The SNES writes the RAM too (mirrored every 4 KiB in $68-$6F:0000-7FFF).
    s.write_a(0x6F1FFE, 0xAB);
    CHECK(s.read_a(0x680FFE, 0) == 0xAB);
    // A reset keeps the data RAM (the battery's); the program starts over.
    s.reset();
    CHECK(s.read_a(0x680FFE, 0) == 0xAB);
    s.run_frame();
    CHECK(s.dsp_chip()->pc() == 0x0011);
  }

  {  // the console: the firmware by name, and the data RAM as the battery file
    SnesConsole c;
    RomBuilder b = cart("F1 ROC II");
    std::string error;
    CHECK(!c.load(b.rom.data(), b.rom.size(), error));
    CHECK(error.find("st010.rom") != std::string::npos);
    RomBuilder b11 = cart("2DAN MORITA SHOUGI");
    CHECK(!c.load(b11.rom.data(), b11.rom.size(), error));
    CHECK(error.find("st011.rom") != std::string::npos);
  }

  if (argc > 1) {  // the ST010's firmware: command $06, a signed multiply
    RomBuilder b = cart("F1 ROC II");
    Snes s;
    s.set_dsp_firmware(read_file(argv[1]));
    std::string error;
    CHECK(s.load(b.rom, error));
    s.run_frame();
    auto w16 = [&](u32 a, u16 v) {
      s.write_a(0x680000 + a, u8(v));
      s.write_a(0x680001 + a, u8(v >> 8));
    };
    w16(0x0000, 1234);
    w16(0x0002, u16(-567));
    s.write_a(0x680020, 0x06);  // the command
    s.write_a(0x680021, 0x80);  // go
    (void)s.read_a(0x600000, 0);  // the DR handshake starts it
    (void)s.read_a(0x600000, 0);
    s.run_frame();
    CHECK(s.read_a(0x680021, 0) == 0x00);  // done
    u32 r = 0;
    for (int i = 0; i < 4; ++i) r |= u32(s.read_a(u32(0x680010 + i), 0)) << (8 * i);
    CHECK(r == u32(2 * 1234 * -567));
  }
  if (argc > 2) {  // the ST011's firmware: it starts and waits for the SNES
    RomBuilder b = cart("2DAN MORITA SHOUGI");
    Snes s;
    s.set_dsp_firmware(read_file(argv[2]));
    std::string error;
    CHECK(s.load(b.rom, error));
    s.run_frame();
    const u16 pc = s.dsp_chip()->pc();
    s.run_frame();
    CHECK(s.dsp_chip()->pc() == pc);  // (a wait loop, not running wild)
    CHECK((s.read_a(0x600001, 0) & 0x80) != 0);
  }
  return test_exit_code("snes_st01x_test");
}
