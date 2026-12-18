// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The uPD7725 running the DSP-1B's own firmware (given on the command line;
// not part of Nukora), driven the way games drive it: a command byte, then
// 16-bit parameters, each byte when SR's RQM says the chip is ready, then
// the results. Commands with exact answers: multiply (0x00), sine/cosine
// (0x04: the quarter angles), and the radius (0x08: x^2 + y^2 + z^2, doubled).
// Also: the boards' address maps, a missing firmware, save states.
//
//   snes_dsp1_test <dsp1b.rom>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

struct Board {
  std::unique_ptr<Snes> s = std::make_unique<Snes>();
  u32 dr = 0x308000, sr = 0x30C000;
  double hz = Cpu::master_clock_hz(Region::Ntsc);
  u64 t = 0;

  Board(const std::vector<u8>& firmware, u8 map = 0x20, size_t rom_size = 0x20000) {
    RomBuilder b;
    b.rom.resize(rom_size, 0);
    b.rom[0x7FD5] = map;
    b.rom[0x7FD6] = 0x03;  // ROM + DSP
    b.native();
    b.loop();
    if (map == 0x21) {  // (HiROM: header and code in the upper half of bank 0)
      std::copy(b.rom.begin(), b.rom.begin() + 0x8000, b.rom.begin() + 0x8000);
      std::fill(b.rom.begin() + 0x7FC0, b.rom.begin() + 0x8000, u8(0));
    }
    s->set_dsp_firmware(firmware);
    std::string error;
    CHECK(s->load(b.rom, error));
    if (!s->dsp_chip()) {
      std::printf("no DSP on this board: %s\n", error.c_str());
      std::exit(1);
    }
  }
  bool ready() { return s->read_a(sr, 0) & 0x80; }
  // Lets the chip run until it asks for (or offers) the next byte. (A game's
  // polling loop takes a few CPU cycles a turn: the chip always gets ~40
  // master clocks first, as it would.)
  bool wait() {
    s->dsp_chip()->run_until(t += 40, hz);
    for (int i = 0; i < 200000; ++i) {
      if (ready()) return true;
      s->dsp_chip()->run_until(t += 40, hz);
    }
    return false;
  }
  void put8(u8 v) {
    CHECK(wait());
    s->write_a(dr, v);
  }
  void put16(u16 v) {
    put8(u8(v));
    put8(u8(v >> 8));
  }
  u16 get16() {
    CHECK(wait());
    const u8 lo = s->read_a(dr, 0);
    CHECK(wait());
    const u8 hi = s->read_a(dr, 0);
    return u16(hi << 8 | lo);
  }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <dsp1b.rom>\n", argv[0]);
    return 2;
  }
  std::ifstream in(argv[1], std::ios::binary);
  const std::vector<u8> firmware((std::istreambuf_iterator<char>(in)), {});
  CHECK_EQ(firmware.size(), Upd7725::kFirmwareSize);
  if (firmware.size() != Upd7725::kFirmwareSize) return test_exit_code("snes_dsp1_test");

  {  // multiply: (a x b) >> 15
    Board d(firmware);
    const struct {
      s16 a, b;
    } cases[] = {{0x4000, 0x6000}, {0x7FFF, 0x7FFF}, {-0x4000, 0x2000}, {0x1234, -0x0567}, {0, 0x7FFF}};
    for (const auto& c : cases) {
      d.put8(0x00);
      d.put16(u16(c.a));
      d.put16(u16(c.b));
      const s16 got = s16(d.get16());
      const s16 want = s16((s32(c.a) * s32(c.b)) >> 15);
      if (got != want) std::printf("multiply %d x %d: got %d, want %d\n", c.a, c.b, got, want);
      CHECK_EQ(got, want);
    }
  }
  {  // sine and cosine of the quarter angles, times a radius
    Board d(firmware);
    auto triangle = [&](u16 angle, s16 radius, s16& sin_r, s16& cos_r) {
      d.put8(0x04);
      d.put16(angle);
      d.put16(u16(radius));
      sin_r = s16(d.get16());
      cos_r = s16(d.get16());
    };
    s16 sn, cs;
    triangle(0x0000, 0x4000, sn, cs);
    CHECK(sn == 0 && std::abs(cs - 0x4000) <= 2);
    triangle(0x4000, 0x4000, sn, cs);  // 90 degrees
    CHECK(std::abs(sn - 0x4000) <= 2 && std::abs(cs) <= 2);
    triangle(0x8000, 0x4000, sn, cs);  // 180
    CHECK(std::abs(sn) <= 2 && std::abs(cs + 0x4000) <= 2);
    triangle(0x2000, 0x4000, sn, cs);  // 45: both 0x4000 x 0.7071
    CHECK(std::abs(sn - 0x2D41) <= 4 && std::abs(cs - 0x2D41) <= 4);
    std::printf("DSP-1 triangle(45 deg, 0x4000) = %04X, %04X\n", u16(sn), u16(cs));
  }
  {  // 0x08 (radius): the length squared of a vector, 32 bits, doubled
    Board d(firmware);
    d.put8(0x08);
    d.put16(300);
    d.put16(400);
    d.put16(1200);
    const u16 lo = d.get16();
    const u16 hi = d.get16();
    const u32 got = u32(hi) << 16 | lo;
    std::printf("DSP-1 radius of (300, 400, 1200): %u\n", got);
    CHECK_EQ(got, 2u * (300u * 300 + 400 * 400 + 1200 * 1200));  // (the firmware's fixed point: x2)
  }
  {  // the other boards' maps: LoROM 2 MiB at $60-$6F:0000/4000, HiROM at $00-$1F:6000/7000
    Board big(firmware, 0x20, 0x200000);
    big.dr = 0x600000;
    big.sr = 0x604000;
    big.put8(0x00);
    big.put16(0x4000);
    big.put16(0x4000);
    CHECK_EQ(big.get16(), 0x2000);
    Board hi(firmware, 0x21, 0x40000);
    hi.dr = 0x006000;
    hi.sr = 0x007000;
    hi.put8(0x00);
    hi.put16(0x4000);
    hi.put16(0x2000);
    CHECK_EQ(hi.get16(), 0x1000);
  }
  {  // no firmware: refused, by name
    RomBuilder b;
    b.rom[0x7FD6] = 0x03;
    Snes s;
    std::string error;
    CHECK(!s.load(b.rom, error));
    CHECK(error.find("DSP-1") != std::string::npos);
    s.set_dsp_firmware(std::vector<u8>(100, 0));
    CHECK(!s.load(b.rom, error));
    CHECK(error.find("8192") != std::string::npos);
  }
  {  // save states: a command half given finishes after a load
    Board a(firmware);
    a.put8(0x00);
    a.put16(0x3000);
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      a.s->serialize(ar);
    }
    Board b(firmware);
    {
      Archive ar(state, Archive::Mode::Load);
      b.s->serialize(ar);
      CHECK(ar.ok());
    }
    b.t = a.t;
    b.put16(0x4000);
    CHECK_EQ(b.get16(), 0x1800);
  }
  {  // the console finds dsp1b.rom in the player's firmware folder, or says where it should be
    RomBuilder b;
    b.rom[0x7FD6] = 0x03;
    b.native();
    b.loop();
    SnesConsole c;
    std::string error;
    c.set_firmware_dir("/nowhere");
    CHECK(!c.load(b.rom.data(), b.rom.size(), error));
    CHECK(error.find("dsp1b.rom") != std::string::npos && error.find("/nowhere") != std::string::npos);
    const std::string arg = argv[1];
    c.set_firmware_dir(arg.substr(0, arg.find_last_of("/\\")));
    CHECK(c.load(b.rom.data(), b.rom.size(), error));
    CHECK(c.snes().dsp_chip() != nullptr);
  }
  return test_exit_code("snes_dsp1_test");
}
