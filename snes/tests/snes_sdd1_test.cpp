// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The S-DD1: its header and maps (a 6 MiB LoROM game is not ExHiROM; the four
// 1 MiB windows at $C0-$FF; the $20-$3F fold), its registers, and
// decompression through the SNES's own DMA: only the channel the S-DD1 was
// told about, only at its source address, for its byte count, then the
// channel is released and the same address reads ROM again. Plus cases whose
// output follows from the algorithm by hand (an all-zero stream gives zeros;
// the first bits of an all-ones stream), and save states mid-stream.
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

  explicit Board(size_t rom_size = 0x600000) {
    b.rom.resize(rom_size, 0);
    b.rom[0x7FD5] = 0x32;  // S-DD1 map (FastROM)
    b.rom[0x7FD6] = 0x43;  // S-DD1
    b.rom[0x7FD7] = 0x0D;
    b.native();
    b.code({0xA9, 0x80, 0x8D, 0x00, 0x01, 0xA9, 0xFE, 0x8D, 0x01, 0x01, 0x4C, 0x00, 0x01});  // to BRA * at $0100
    for (u32 m = 0; m < rom_size >> 20; ++m) b.rom[m << 20 | 0x7000] = u8(0xA0 + m);  // each MiB's marker
  }
  void load() {
    std::string error;
    CHECK(s->load(b.rom, error));
    CHECK(s->sdd1() != nullptr);
    s->run_frame();
  }
  void w(u32 a, u8 v) { s->write_a(a, v); }
  u8 r(u32 a) { return s->read_a(a, 0xEE); }
  // DMA channel `ch`: `size` bytes from `src` (fixed) to WRAM $7E:2000 via WMDATA.
  void dma(int ch, u32 src, u16 size, bool enable = true) {
    const u16 base = u16(0x4300 + ch * 16);
    w(0x2181, 0x00);
    w(0x2182, 0x20);
    w(0x2183, 0x00);
    w(base + 0, 0x08);  // A to B, fixed A address, one register
    w(base + 1, 0x80);  // WMDATA
    w(base + 2, u8(src));
    w(base + 3, u8(src >> 8));
    w(base + 4, u8(src >> 16));
    w(base + 5, u8(size));
    w(base + 6, u8(size >> 8));
    if (enable) {
      w(0x4800, u8(1 << ch));
      w(0x4801, u8(1 << ch));
    }
    w(0x420B, u8(1 << ch));
    s->run_frame();  // (the DMA runs on the CPU's next cycle)
  }
  u8 wram(u32 i) { return s->wram()[0x2000 + i]; }
};

}  // namespace

int main(int, char**) {
  {  // header and maps
    Board g;
    g.load();
    CHECK(g.s->cartridge().map() == Cartridge::Map::LoRom);  // (6 MiB, yet LoROM)
    CHECK(g.r(0xC07000) == 0xA0);
    CHECK(g.r(0xD07000) == 0xA1);
    CHECK(g.r(0xE07000) == 0xA2);
    CHECK(g.r(0xF07000) == 0xA3);
    g.w(0x4804, 0x05);
    CHECK(g.r(0x4804) == 0x05);
    CHECK(g.r(0xC07000) == 0xA5);
    g.w(0x4807, 0x84);
    CHECK(g.r(0xF07000) == 0xA4);
    CHECK(g.r(0x00F000) == 0xA0);       // $00: the first MiB, LoROM
    CHECK(g.r(0x20F000) == 0xA1);       // $20: the second MiB...
    g.w(0x4805, 0x81);
    CHECK(g.r(0x20F000) == 0xA0);       // ...folded onto the first
    CHECK(g.r(0xA0F000) == 0xA0);       // ($A0: by $4807's bit 7, set above)
    g.w(0x4807, 0x04);
    CHECK(g.r(0xA0F000) == 0xA1);
  }

  {  // decompression through DMA: an all-zero stream (every code word "0":
     // runs of the more probable bit, which stays 0) gives zeros
    Board g;
    for (u32 i = 0; i < 0x100; ++i) g.b.rom[0x010000 + i] = 0x00;
    g.b.rom[0x010000] = 0x00;  // header: 2 bitplanes, context 0
    g.b.rom[0x010100] = 0x5A;  // (past the stream)
    g.load();
    for (int i = 0; i < 64; ++i) g.s->wram()[0x2000 + i] = 0xAA;
    g.dma(2, 0xC10000, 32);
    bool zeros = true;
    for (int i = 0; i < 32; ++i) zeros = zeros && g.wram(u32(i)) == 0x00;
    CHECK(zeros);
    CHECK(g.wram(32) == 0xAA);
    CHECK((g.r(0x4801) & 0x04) == 0);   // channel released
    CHECK(g.r(0xC10000) == 0x00);       // the address reads ROM again
    // Another channel, not given to the S-DD1, copies the ROM as it is.
    g.dma(3, 0xC10100, 4, false);
    CHECK(g.wram(0) == 0x5A && g.wram(3) == 0x5A);
  }

  {  // the first bits of an all-ones stream, by hand: header $0F (2 bitplanes,
     // context 0), then 1s. Each new context starts in state 0 (order 0 code
     // words of one bit after the 1: run count 0, so a lone 1, which flips its
     // more probable bit). Plane 0 and 1 alternate: the first two bits of each
     // plane are 1; the fifth bit (plane 0, context 1, now in state 25 with
     // MPS 1) reads another lone 1, now the less probable bit after an MPS
     // of 1: 1 ^ 1 = 0.
    Board g;
    g.b.rom[0x020000] = 0x0F;
    for (u32 i = 1; i < 0x100; ++i) g.b.rom[0x020000 + i] = 0xFF;
    g.load();
    g.dma(0, 0xC20000, 2);
    CHECK((g.wram(0) & 0xE0) == 0xC0);
    CHECK((g.wram(1) & 0xC0) == 0xC0);
  }

  {  // the same stream, all at once or split by a save state
    std::vector<u8> stream(0x400);
    u32 x = 12345;
    for (u8& v : stream) {
      x = x * 1103515245u + 12345u;
      v = u8(x >> 16);
    }
    auto board = [&](u8 header) {
      auto g = std::make_unique<Board>();
      for (size_t i = 0; i < stream.size(); ++i) g->b.rom[0x030000 + i] = stream[i];
      g->b.rom[0x030000] = header;
      g->load();
      // Channel 5's registers (watched by the S-DD1); no DMA: the CPU's own
      // reads of the source address take the bytes.
      g->w(0x4352, 0x00);
      g->w(0x4353, 0x00);
      g->w(0x4354, 0xC3);
      g->w(0x4355, 64);
      g->w(0x4356, 0);
      g->w(0x4800, 0x20);
      g->w(0x4801, 0x20);
      return g;
    };
    for (u8 header : {u8(0x00), u8(0x5F), u8(0x93), u8(0xE7)}) {  // the four bitplane layouts
      auto whole = board(header);
      std::vector<u8> want;
      for (int i = 0; i < 64; ++i) want.push_back(whole->r(0xC30000));
      CHECK((whole->r(0x4801) & 0x20) == 0);
      auto first = board(header);
      std::vector<u8> got;
      for (int i = 0; i < 29; ++i) got.push_back(first->r(0xC30000));
      std::vector<u8> state;
      {
        Archive ar(state, Archive::Mode::Save);
        first->s->serialize(ar);
      }
      auto second = board(0x00);
      {
        Archive ar(state, Archive::Mode::Load);
        second->s->serialize(ar);
        CHECK(ar.ok());
      }
      for (int i = 29; i < 64; ++i) got.push_back(second->r(0xC30000));
      CHECK(got == want);
      bool varied = false;
      for (u8 v : want) varied = varied || v != want[0];
      CHECK(varied);
    }
  }

  return test_exit_code("snes_sdd1_test");
}
