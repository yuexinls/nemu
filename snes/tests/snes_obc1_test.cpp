// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The OBC-1: its RAM at $6000 (8 KiB even when the header says less), the
// sprite ports for both tables, the packed high bits, the registers being
// RAM too, the settings taken from RAM at power-on, battery and save states.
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
std::unique_ptr<Snes> boot(u8 ram_size = 0x03) {
  RomBuilder b;
  b.rom[0x7FD5] = 0x20;
  b.rom[0x7FD6] = 0x25;  // OBC-1 + RAM + battery
  b.rom[0x7FD8] = ram_size;
  b.native();
  b.code({0x80, 0xFE});
  auto s = std::make_unique<Snes>();
  std::string error;
  CHECK(s->load(b.rom, error));
  CHECK(s->obc1() != nullptr);
  s->run_frame();
  return s;
}
}  // namespace

int main(int, char**) {
  {
    auto s = boot();
    auto& ram = s->cartridge().sram();
    CHECK(ram.size() == 0x2000);
    auto w = [&](u32 a, u8 v) { s->write_a(a, v); };
    auto r = [&](u32 a) { return s->read_a(a, 0xEE); };
    // Plain RAM, in every bank's window.
    w(0x006000, 0x11);
    w(0x807123, 0x22);
    CHECK(ram[0] == 0x11 && ram[0x1123] == 0x22);
    CHECK(r(0x3F6000) == 0x11);
    // Table at $1C00 (bit 0 of $1FF5 clear): sprite 5's bytes.
    w(0x7FF5, 0x00);
    w(0x7FF6, 0x05);
    for (int i = 0; i < 4; ++i) w(u32(0x7FF0 + i), u8(0xA0 + i));
    for (int i = 0; i < 4; ++i) CHECK(ram[0x1C00 + 5 * 4 + i] == 0xA0 + i);
    CHECK(r(0x7FF2) == 0xA2);
    // Its high bits: byte $1C00 + $200 + 5/4, bits 2-3 (5 % 4 = 1).
    ram[0x1E01] = 0xFF;
    w(0x7FF4, 0x02);
    CHECK(ram[0x1E01] == 0xFB);  // (11 11 10 11: only its pair changed)
    CHECK(r(0x7FF4) == 0xFB);
    // The registers are RAM too.
    CHECK(ram[0x1FF5] == 0x00 && ram[0x1FF6] == 0x05);
    // Table at $1800: sprite 127.
    w(0x7FF5, 0x01);
    w(0x7FF6, 0x7F);
    w(0x7FF3, 0x5A);
    CHECK(ram[0x1800 + 127 * 4 + 3] == 0x5A);
    w(0x7FF4, 0x03);
    CHECK((ram[0x1800 + 0x200 + 31] >> 6) == 3);
    // Save states.
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      s->serialize(ar);
    }
    auto t = boot();
    {
      Archive ar(state, Archive::Mode::Load);
      t->serialize(ar);
      CHECK(ar.ok());
    }
    t->write_a(0x7FF0, 0x77);
    CHECK(t->cartridge().sram()[0x1800 + 127 * 4] == 0x77);
    // Power-on: the settings come from RAM ($1FF5/$1FF6 as the battery kept them).
    s->power();
    s->write_a(0x7FF1, 0x66);
    CHECK(ram[0x1800 + 127 * 4 + 1] == 0x66);
  }
  {  // a battery file copied in after power-on (as the frontend does) still sets it up
    auto s = boot();
    auto& ram = s->cartridge().sram();
    s->power();
    ram[0x1FF5] = 0x01;
    ram[0x1FF6] = 0x09;
    s->write_a(0x7FF0, 0x42);
    CHECK(ram[0x1800 + 9 * 4] == 0x42);
  }
  {  // a header that says 2 KiB: still the chip's 8 KiB
    auto s = boot(0x01);
    CHECK(s->cartridge().sram().size() == 0x2000);
  }
  return test_exit_code("snes_obc1_test");
}
