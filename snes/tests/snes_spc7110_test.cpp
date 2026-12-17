// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SPC7110: header (a 5 MiB HiROM game is not ExHiROM), the maps (program
// ROM, the three data ROM windows and their page registers, $4834's size
// limit, battery RAM behind $4830), the data port's modes, the arithmetic
// unit, the decompression unit (table lookup, a zero stream, tiles in all
// three modes, the start offset, save states mid-stream), and the RTC-4513
// (time given, read back as BCD nibbles, seconds going by with emulated
// time, writing a new time, 12-hour mode).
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

  // A HiROM SPC7110 cartridge: 1 MiB program ROM + data ROM.
  explicit Board(size_t rom_size = 0x500000, bool rtc = true) {
    b.rom.assign(rom_size, 0);
    b.rom[0x8000] = 0x78;  // $C0:8000 (= $00:8000): SEI; BRA *
    b.rom[0x8001] = 0x80;
    b.rom[0x8002] = 0xFE;
    b.rom[0xFFFC] = 0x00;  // reset vector
    b.rom[0xFFFD] = 0x80;
    b.rom[0xFFD5] = 0x3A;  // HiROM, FastROM (SPC7110)
    b.rom[0xFFD6] = rtc ? 0xF9 : 0xF5;
    b.rom[0xFFD7] = 0x0C;
    b.rom[0xFFD8] = 0x03;  // 8 KiB of RAM
    b.rom[0xFFBF] = 0x00;  // custom chip: SPC7110
    for (u32 m = 0; m < rom_size >> 20; ++m) b.rom[m << 20 | 0x0123] = u8(0xB0 + m);  // each MiB's marker
  }
  void load() {
    std::string error;
    CHECK(s->load(b.rom, error));
    CHECK(s->spc7110() != nullptr);
    s->run_frame();
  }
  void w(u32 a, u8 v) { s->write_a(a, v); }
  u8 r(u32 a) { return s->read_a(a, 0xEE); }
};

}  // namespace

int main(int, char**) {
  {  // header, maps, RAM
    Board g;
    g.load();
    CHECK(g.s->cartridge().map() == Cartridge::Map::HiRom);
    CHECK(g.s->cartridge().sram().size() == 0x2000);
    CHECK(g.r(0xC00123) == 0xB0);  // program ROM
    CHECK(g.r(0xD00123) == 0xB1);  // data page 0 = file MiB 1
    CHECK(g.r(0xE00123) == 0xB1);  // page 1, but $4834 = 0 allows 1 MiB of data ROM: mirrored
    g.w(0x4834, 0x01);             // 2 MiB
    CHECK(g.r(0xE00123) == 0xB2);
    CHECK(g.r(0xF00123) == 0xB1);  // page 2: mirrored within the 2 MiB
    g.w(0x4834, 0x02);             // 4 MiB
    CHECK(g.r(0xF00123) == 0xB3);
    g.w(0x4833, 0x04);             // page 4: bit 22 reads 0 below 8 MiB
    CHECK(g.r(0xF00123) == 0x00);
    g.w(0x4833, 0x03);
    CHECK(g.r(0xF00123) == 0xB4);
    g.w(0x4831, 0x02);
    CHECK(g.r(0x4831) == 0x02);
    CHECK(g.r(0xD00123) == 0xB3);
    // $00-$0F:8000+ shows the program ROM HiROM style; $10-$1F the D window.
    CHECK(g.r(0x008000) == 0x78);
    CHECK(g.r(0x808001) == 0x80);
    CHECK(g.r(0x100123 | 0x8000) == 0x00);  // ($10:8123: page 2's MiB, offset $8123)
    // Battery RAM only while $4830 bit 7.
    g.w(0x006000, 0x55);
    CHECK(g.s->cartridge().sram()[0] != 0x55);
    CHECK(g.r(0x006000) == 0xEE);  // (open bus)
    g.w(0x4830, 0x80);
    g.w(0x006000, 0x55);
    g.w(0x807FFF, 0x66);
    CHECK(g.s->cartridge().sram()[0] == 0x55 && g.s->cartridge().sram()[0x1FFF] == 0x66);
    CHECK(g.r(0x306000) == 0x55);
  }

  {  // the data port
    Board g(0x200000, false);
    for (u32 i = 0; i < 0x100; ++i) g.b.rom[0x100000 + 0x2000 + i] = u8(i);
    g.load();
    auto ptr = [&](u32 a) {
      g.w(0x4811, u8(a));
      g.w(0x4812, u8(a >> 8));
      g.w(0x4813, u8(a >> 16));
    };
    g.w(0x4818, 0x00);  // step 1, no offset
    ptr(0x2010);
    CHECK(g.r(0x4810) == 0x10);
    CHECK(g.r(0x4810) == 0x11);
    CHECK(g.r(0x4811) == 0x12);
    g.w(0x4816, 0x04);  // step 4
    g.w(0x4817, 0x00);
    g.w(0x4818, 0x01);
    ptr(0x2020);
    CHECK(g.r(0x4810) == 0x20);
    CHECK(g.r(0x4810) == 0x24);
    g.w(0x4816, 0xFE);  // step -2, signed
    g.w(0x4817, 0xFF);
    g.w(0x4818, 0x05);
    ptr(0x2030);
    CHECK(g.r(0x4810) == 0x30);
    CHECK(g.r(0x4810) == 0x2E);
    // With the offset: read at pointer + offset; stepping the offset (bit 4).
    g.w(0x4814, 0x05);
    g.w(0x4815, 0x00);
    g.w(0x4818, 0x12);  // offset used; step 1 adds to the offset
    ptr(0x2040);
    CHECK(g.r(0x4810) == 0x45);
    CHECK(g.r(0x4810) == 0x46);
    CHECK(g.r(0x4811) == 0x40);  // (the pointer stayed)
    // Mode 1 (bits 5-6 = 1): writing $4814 adds the offset to the pointer.
    g.w(0x4818, 0x20);
    ptr(0x2050);
    g.w(0x4815, 0x00);
    g.w(0x4814, 0x03);
    CHECK(g.r(0x4811) == 0x53);
    CHECK(g.r(0x4810) == 0x53);
    // Mode 3: each read of $481A does.
    g.w(0x4818, 0x60);
    ptr(0x2060);
    g.w(0x4814, 0x08);
    (void)g.r(0x481A);
    CHECK(g.r(0x4811) == 0x68);
    CHECK(g.r(0x4810) == 0x68);
  }

  {  // the arithmetic unit
    Board g(0x200000, false);
    g.load();
    auto set = [&](u16 base, u32 v, int n) {
      for (int i = 0; i < n; ++i) g.w(u16(base + i), u8(v >> (8 * i)));
    };
    auto get = [&](u16 base, int n) {
      u32 v = 0;
      for (int i = 0; i < n; ++i) v |= u32(g.r(u16(base + i))) << (8 * i);
      return v;
    };
    g.w(0x482E, 0);
    set(0x4820, 1234, 2);
    set(0x4824, 5678, 2);
    CHECK(get(0x4828, 4) == 1234u * 5678u);
    g.w(0x482E, 1);
    set(0x4820, u16(-300), 2);
    set(0x4824, 200, 2);
    CHECK(get(0x4828, 4) == u32(-60000));
    g.w(0x482E, 0);
    set(0x4820, 1000003, 4);
    set(0x4826, 1000, 2);
    CHECK(get(0x4828, 4) == 1000 && get(0x482C, 2) == 3);
    g.w(0x482E, 1);
    set(0x4820, u32(-1000003), 4);
    set(0x4826, 1000, 2);
    CHECK(get(0x4828, 4) == u32(-1000) && get(0x482C, 2) == u16(-3));
    set(0x4820, 77, 4);
    set(0x4826, 0, 2);  // by zero: quotient 0, remainder the dividend
    CHECK(get(0x4828, 4) == 0 && get(0x482C, 2) == 77);
    CHECK((g.r(0x482F) & 0x80) == 0);
  }

  {  // decompression
    Board g(0x200000, false);
    u8* d = g.b.rom.data() + 0x100000;
    // Table at $00:1000: entries (mode, address).
    auto entry = [&](int i, u8 mode, u32 at) {
      d[0x1000 + i * 4 + 0] = mode;
      d[0x1000 + i * 4 + 1] = u8(at >> 16);
      d[0x1000 + i * 4 + 2] = u8(at >> 8);
      d[0x1000 + i * 4 + 3] = u8(at);
    };
    entry(0, 0, 0x2000);  // zeros: every symbol the more probable
    entry(1, 1, 0x2000);
    entry(2, 2, 0x2000);
    u32 x = 99;
    for (u32 i = 0; i < 0x4000; ++i) {
      x = x * 1103515245u + 12345u;
      d[0x8000 + i] = u8(x >> 16);
    }
    entry(3, 0, 0x8000);
    entry(4, 1, 0x8000);
    entry(5, 2, 0x8000);
    entry(6, 3, 0x8000);  // (invalid)
    g.load();
    auto start = [&](int i, u16 skip = 0) {
      g.w(0x4801, 0x00);
      g.w(0x4802, 0x10);
      g.w(0x4803, 0x00);
      g.w(0x4804, u8(i));
      g.w(0x480B, skip ? 0x02 : 0x00);
      g.w(0x4805, u8(skip));
      g.w(0x4806, u8(skip >> 8));
    };
    for (int i = 0; i < 3; ++i) {
      start(i);
      CHECK((g.r(0x480C) & 0x80) != 0);
      bool zeros = true;
      for (int k = 0; k < 256; ++k) zeros = zeros && g.r(0x4800) == 0;
      CHECK(zeros);
    }
    // Random data: the three modes give different, varied streams; $50:xxxx
    // reads the same port; the length counter counts down.
    std::vector<u8> out[3];
    for (int i = 0; i < 3; ++i) {
      start(3 + i);
      g.w(0x4809, 0x00);
      g.w(0x480A, 0x01);
      for (int k = 0; k < 128; ++k) out[i].push_back(g.r(k & 1 ? 0x500000 : 0x4800));
      CHECK(g.r(0x4809) == 0x80 && g.r(0x480A) == 0x00);
    }
    CHECK(out[0] != out[1] && out[1] != out[2]);
    int distinct = 0;
    for (int v = 0; v < 256; ++v)
      for (u8 b : out[2])
        if (b == v) {
          ++distinct;
          break;
        }
    CHECK(distinct > 32);
    // Starting 16 rows in ($480B bit 1) is the same as reading past them:
    // 2 tiles of 1 bpp (8 rows each) = 16 bytes.
    start(3, 16);
    std::vector<u8> skipped;
    for (int k = 0; k < 32; ++k) skipped.push_back(g.r(0x4800));
    CHECK(std::vector<u8>(out[0].begin() + 16, out[0].begin() + 48) == skipped);
    // Mode 3: not started (the status stays clear; reads give 0).
    g.w(0x4804, 6);
    g.w(0x4806, 0);
    CHECK((g.r(0x480C) & 0x80) == 0);
    CHECK(g.r(0x4800) == 0);
    // Save states mid-stream.
    start(5);
    for (int k = 0; k < 45; ++k) (void)g.r(0x4800);
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      g.s->serialize(ar);
    }
    Board h(0x200000, false);
    h.b.rom = g.b.rom;
    h.load();
    {
      Archive ar(state, Archive::Mode::Load);
      h.s->serialize(ar);
      CHECK(ar.ok());
    }
    bool same = true;
    for (int k = 45; k < 128; ++k) same = same && h.r(0x4800) == out[2][size_t(k)];
    CHECK(same);
  }

  {  // the RTC-4513
    Board g(0x200000, true);
    g.load();
    // 2026-12-17 19:59:58, a Thursday.
    const s64 t = (20804LL) * 86400 + 19 * 3600 + 59 * 60 + 58;
    g.s->spc7110()->set_time(t);
    auto rtc_read_all = [&]() {
      std::vector<u8> v;
      g.w(0x4840, 0x01);
      g.w(0x4841, 0x03);  // read
      g.w(0x4841, 0x00);  // from register 0
      for (int i = 0; i < 16; ++i) v.push_back(g.r(0x4841));
      g.w(0x4840, 0x00);
      return v;
    };
    CHECK(g.r(0x4842) == 0x80);
    auto v = rtc_read_all();
    CHECK(v[0] == 8 && v[1] == 5);   // 58 s
    CHECK(v[2] == 9 && v[3] == 5);   // 59 min
    CHECK(v[4] == 9 && v[5] == 1);   // 19 h
    CHECK(v[6] == 7 && v[7] == 1);   // the 17th
    CHECK(v[8] == 2 && v[9] == 1);   // December
    CHECK(v[10] == 6 && v[11] == 2); // (20)26
    CHECK(v[12] == 4);               // Thursday
    // Three seconds of emulated time: 20:00:01.
    for (int f = 0; f < 181; ++f) g.s->run_frame();
    v = rtc_read_all();
    CHECK(v[0] == 1 && v[1] == 0 && v[2] == 0 && v[3] == 0 && v[4] == 0 && v[5] == 2);
    // Writing a time: 23:59:59 on 2027-02-28, then two seconds: March 1st.
    g.w(0x4840, 0x01);
    g.w(0x4841, 0x0C);  // write
    g.w(0x4841, 0x00);
    const u8 nib[13] = {9, 5, 9, 5, 3, 2, 8, 2, 2, 0, 7, 2, 0};
    for (u8 n : nib) g.w(0x4841, n);
    g.w(0x4840, 0x00);
    for (int f = 0; f < 121; ++f) g.s->run_frame();
    v = rtc_read_all();
    CHECK(v[4] == 0 && v[5] == 0 && v[6] == 1 && v[7] == 0 && v[8] == 3 && v[9] == 0);
    CHECK(v[12] == 1);  // (the weekday counted on)
    // 12-hour mode (register F bit 2 clear): 15:00 reads as 3 PM.
    g.w(0x4840, 0x01);
    g.w(0x4841, 0x0C);
    g.w(0x4841, 0x04);
    g.w(0x4841, 0x05);  // hour 15 (24-hour)
    g.w(0x4841, 0x01);
    g.w(0x4840, 0x00);
    g.w(0x4840, 0x01);
    g.w(0x4841, 0x0C);
    g.w(0x4841, 0x0F);
    g.w(0x4841, 0x00);  // F: 12-hour
    g.w(0x4840, 0x00);
    v = rtc_read_all();
    CHECK(v[4] == 3 && (v[5] & 3) == 0 && (v[5] & 4) != 0);
    // Without its chip select, nothing.
    CHECK(g.r(0x4841) == 0);
  }

  return test_exit_code("snes_spc7110_test");
}
