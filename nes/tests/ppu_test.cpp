// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/tests/test_util.h"
#include <vector>

#include "nes/core/mapper.h"
#include "nes/core/ppu.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {

struct Fixture {
  std::unique_ptr<Cartridge> cart;
  Ppu ppu;
  explicit Fixture(bool vertical = false) {
    auto rom = test::make_nrom({0xEA});
    rom[6] = vertical ? 1 : 0;
    std::string err;
    cart = Cartridge::load(rom.data(), rom.size(), err);
    ppu.attach(&cart->mapper());
    ppu.power_on();
  }
  void tick(int n) {
    for (int i = 0; i < n; ++i) ppu.tick();
  }
  void set_addr(u16 a) {
    ppu.write_reg(6, a >> 8);
    ppu.write_reg(6, a & 0xFF);
  }
};

constexpr int kFrameDots = 341 * 262;

// A $2007 read as a CPU makes it: never on the cycle right after another one
// (the PPU ignores a read that comes too soon; tested separately below).
u8 rd7(Ppu& ppu) {
  for (int i = 0; i < 12; ++i) ppu.tick();
  return ppu.read_reg(7);
}

// Logs every address the PPU puts on its external bus (what the MMC3 watches for A12).
struct AddressProbe final : Mapper {
  struct Access {
    u16 addr;
    int line, dot;
  };
  const Ppu* ppu = nullptr;
  std::vector<Access> log;
  explicit AddressProbe(CartData& c) : Mapper(c) { wants_ppu_address_ = true; }
  const char* name() const override { return "probe"; }
  bool cpu_peek(u16, u8&) const override { return false; }
  void cpu_write(u16, u8) override {}
  u8 ppu_read(u16) override { return 0; }
  void ppu_write(u16, u8) override {}
  void ppu_address(u16 addr, u64) override { log.push_back({addr, ppu->scanline(), ppu->dot()}); }
};

}  // namespace

int main(int, char**) {
  // --- beam position and vblank flag timing ---
  {
    Fixture f;
    CHECK_EQ(f.ppu.scanline(), 0);
    CHECK_EQ(f.ppu.dot(), 0);
    f.tick(341);
    CHECK_EQ(f.ppu.scanline(), 1);
    CHECK_EQ(f.ppu.dot(), 0);

    Fixture g;
    g.ppu.write_reg(0, 0x80);  // NMI enable
    g.tick(241 * 341 + 1);     // dots up to and including (241,0)
    CHECK(!g.ppu.nmi_line());
    g.tick(1);                 // processes (241,1): flag set
    CHECK(g.ppu.nmi_line());
    CHECK_EQ(g.ppu.scanline(), 241);
    CHECK_EQ(g.ppu.dot(), 2);

    const u8 status = g.ppu.read_reg(2);  // reading clears the flag (and thus the NMI line)
    CHECK_EQ(status & 0x80, 0x80);
    CHECK(!g.ppu.nmi_line());
    CHECK_EQ(g.ppu.read_reg(2) & 0x80, 0);
  }

  // --- vblank is cleared on the pre-render line; NMI needs the enable bit ---
  {
    Fixture f;
    f.tick(241 * 341 + 2);
    CHECK(!f.ppu.nmi_line());       // flag set, but NMI disabled
    f.ppu.write_reg(0, 0x80);       // enabling NMI during vblank raises the line at once
    CHECK(f.ppu.nmi_line());
    f.ppu.write_reg(0, 0x00);
    CHECK(!f.ppu.nmi_line());
    f.ppu.write_reg(0, 0x80);
    f.tick(261 * 341 + 1 - (241 * 341 + 2));  // up to, not including, (261,1)
    CHECK(f.ppu.nmi_line());
    f.tick(1);                                 // (261,1) clears it
    CHECK(!f.ppu.nmi_line());
  }

  // --- frame length: 89342 dots; odd frames lose one dot while rendering ---
  {
    Fixture f;
    int ticks = 0;
    auto frame_len = [&] {
      const u64 start = f.ppu.frame();
      ticks = 0;
      while (f.ppu.frame() == start) {
        f.ppu.tick();
        ++ticks;
      }
      return ticks;
    };
    CHECK_EQ(frame_len(), kFrameDots);  // frame 0, rendering off
    CHECK_EQ(frame_len(), kFrameDots);  // frame 1, rendering off: no skip
    f.ppu.write_reg(1, 0x08);           // background on
    CHECK_EQ(f.ppu.frame() & 1, 0);
    CHECK_EQ(frame_len(), kFrameDots);      // frame 2 (even)
    CHECK_EQ(frame_len(), kFrameDots - 1);  // frame 3 (odd): one dot skipped
    CHECK_EQ(frame_len(), kFrameDots);      // frame 4
  }

  // --- $2006/$2007: auto-increment and the read buffer ---
  {
    Fixture f;
    f.set_addr(0x2000);
    f.ppu.write_reg(7, 0xAB);
    f.ppu.write_reg(7, 0xCD);
    f.set_addr(0x2000);
    CHECK_EQ(rd7(f.ppu), 0x00);  // first read returns the stale buffer
    CHECK_EQ(rd7(f.ppu), 0xAB);
    CHECK_EQ(rd7(f.ppu), 0xCD);

    f.ppu.write_reg(0, 0x04);  // +32 increment
    f.set_addr(0x2000);
    f.ppu.write_reg(7, 1);
    f.ppu.write_reg(7, 2);
    f.ppu.write_reg(0, 0x00);
    f.set_addr(0x2020);
    rd7(f.ppu);
    CHECK_EQ(rd7(f.ppu), 2);
  }

  // --- the write toggle is shared and reset by reading $2002 ---
  {
    Fixture f;
    f.ppu.write_reg(6, 0x21);  // stray first write
    f.ppu.read_reg(2);         // resets the toggle
    f.set_addr(0x2000);
    f.ppu.write_reg(7, 0x77);
    f.set_addr(0x2000);
    rd7(f.ppu);
    CHECK_EQ(rd7(f.ppu), 0x77);
    f.set_addr(0x2100);
    rd7(f.ppu);
    CHECK_EQ(rd7(f.ppu), 0x00);
  }

  // --- palette: unbuffered reads, $3F10 mirrors $3F00, 6-bit values ---
  {
    Fixture f;
    f.set_addr(0x3F00);
    f.ppu.write_reg(7, 0x21);
    f.set_addr(0x3F10);
    CHECK_EQ(rd7(f.ppu) & 0x3F, 0x21);
    f.set_addr(0x3F10);
    f.ppu.write_reg(7, 0x0F);
    f.set_addr(0x3F00);
    CHECK_EQ(rd7(f.ppu) & 0x3F, 0x0F);
    f.set_addr(0x3F01);
    f.ppu.write_reg(7, 0xFF);
    f.set_addr(0x3F01);
    CHECK_EQ(rd7(f.ppu) & 0x3F, 0x3F);
  }

  // --- nametable mirroring follows the cartridge ---
  {
    Fixture h(false);  // horizontal: $2000 == $2400, $2800 == $2C00
    h.set_addr(0x2000);
    h.ppu.write_reg(7, 0x55);
    h.set_addr(0x2400);
    rd7(h.ppu);
    CHECK_EQ(rd7(h.ppu), 0x55);
    h.set_addr(0x2800);
    rd7(h.ppu);
    CHECK_EQ(rd7(h.ppu), 0x00);

    Fixture v(true);  // vertical: $2000 == $2800
    v.set_addr(0x2000);
    v.ppu.write_reg(7, 0x66);
    v.set_addr(0x2800);
    rd7(v.ppu);
    CHECK_EQ(rd7(v.ppu), 0x66);
    v.set_addr(0x2400);
    rd7(v.ppu);
    CHECK_EQ(rd7(v.ppu), 0x00);
  }

  // --- CHR RAM through $2007 reaches the cartridge ---
  {
    Fixture f;  // make_nrom uses 8 KB CHR *ROM*: writes must be ignored
    f.set_addr(0x0010);
    f.ppu.write_reg(7, 0x99);
    f.set_addr(0x0010);
    rd7(f.ppu);
    CHECK_EQ(rd7(f.ppu), 0x00);
  }

  // --- OAM ---
  {
    Fixture f;
    f.ppu.write_reg(3, 0x10);
    f.ppu.write_reg(4, 1);
    f.ppu.write_reg(4, 2);
    f.ppu.write_reg(4, 0xFF);
    CHECK_EQ(f.ppu.oam()[0x10], 1);
    CHECK_EQ(f.ppu.oam()[0x12], 0xFF);
    f.ppu.write_reg(3, 0x12);
    CHECK_EQ(f.ppu.read_reg(4), 0xE3);  // attribute byte: bits 2-4 read as 0
  }

  // --- open-bus decay latch ---
  {
    Fixture f;
    f.ppu.write_reg(0, 0xA5);
    CHECK_EQ(f.ppu.read_reg(1), 0xA5);  // write-only registers read back the latch
    CHECK_EQ(f.ppu.read_reg(5), 0xA5);
    f.tick(3221591 / 2);
    CHECK_EQ(f.ppu.read_reg(1), 0xA5);  // not yet decayed
    f.tick(3221591 / 2 + 10);
    CHECK_EQ(f.ppu.read_reg(1), 0x00);  // ~600 ms without a refresh: every set bit has decayed
  }
  {
    Fixture f;  // a refresh restarts a bit's timer
    f.ppu.write_reg(0, 0xFF);
    f.tick(2000000);
    f.ppu.write_reg(0, 0xFF);
    f.tick(2000000);
    CHECK_EQ(f.ppu.read_reg(1), 0xFF);  // 4M dots since the first write, but only 2M since the last
    f.tick(1500000);
    CHECK_EQ(f.ppu.read_reg(1), 0x00);
  }
  {
    Fixture f;  // $2002 drives only bits 7-5; reading it refreshes just those
    f.ppu.write_reg(0, 0xFF);
    CHECK_EQ(f.ppu.read_reg(2), 0x1F);  // flags are clear: bits 4-0 come from the latch
    CHECK_EQ(f.ppu.read_reg(1), 0x1F);  // bits 7-5 were refreshed with 0
  }
  {
    Fixture f;  // $2007 reads of palette RAM drive only bits 5-0
    f.set_addr(0x3F00);
    f.ppu.write_reg(7, 0x15);
    f.set_addr(0x3F00);        // (address writes also drive the latch, so set the latch last)
    f.ppu.write_reg(0, 0xC0);  // latch = 11000000; $2000 writes leave v alone
    CHECK_EQ(rd7(f.ppu), 0xC0 | 0x15);  // bits 7-6 from the latch, 5-0 from palette RAM
  }

  {
    Fixture f;  // a palette read refreshes bits 5-0 only, so bits 7-6 keep decaying on schedule
    f.set_addr(0x3F00);
    f.ppu.write_reg(7, 0x00);          // palette entry 0 = $00 (power-up contents are not zero)
    f.set_addr(0x3F00);
    f.ppu.write_reg(0, 0xC0);          // latch = 11000000, refreshed now
    f.tick(2000000);
    rd7(f.ppu);                 // palette read at t = 2M: must not refresh bits 7-6
    CHECK_EQ(f.ppu.read_reg(1), 0xC0); // still alive (2M < 3.22M)
    f.tick(1500000);                   // t = 3.5M since the write: decayed, unless wrongly refreshed
    CHECK_EQ(f.ppu.read_reg(1), 0x00);
  }

  {
    Fixture f;  // palette RAM powers up with blargg's console's leftovers (power_up_palette)
    const u8 expect[32] = {0x09, 0x01, 0x00, 0x01, 0x00, 0x02, 0x02, 0x0D, 0x08, 0x10, 0x08, 0x24, 0x00, 0x00, 0x04, 0x2C,
                           0x09, 0x01, 0x34, 0x03, 0x00, 0x04, 0x00, 0x14, 0x08, 0x3A, 0x00, 0x02, 0x00, 0x20, 0x2C, 0x08};
    f.set_addr(0x3F00);
    bool same = true;
    for (int i = 0; i < 32; ++i) same &= (rd7(f.ppu) & 0x3F) == expect[i];
    CHECK(same);
  }

  {
    // $2007 reads one CPU cycle apart (3 dots): the second is ignored, returns the
    // bus as the first left it, and neither increments v nor refills the buffer.
    // Two CPU cycles apart (6 dots) both take effect.
    for (int gap : {3, 6}) {
      Fixture f;
      f.set_addr(0x2000);
      for (u8 v : {0x11, 0x22, 0x33, 0x44}) f.ppu.write_reg(7, v);
      f.set_addr(0x2000);
      rd7(f.ppu);                         // fill the buffer: $11
      const u8 first = rd7(f.ppu);        // $11, buffer <- $22
      for (int i = 0; i < gap; ++i) f.ppu.tick();
      const u8 second = f.ppu.read_reg(7);
      const u8 third = rd7(f.ppu);
      CHECK_EQ(first, 0x11);
      CHECK_EQ(second, gap == 3 ? 0x11 : 0x22);  // ignored: the latch still holds $11
      CHECK_EQ(third, gap == 3 ? 0x22 : 0x33);
    }
  }

  {
    // Sprite overflow is raised where the hardware's evaluation reaches it: with
    // nine sprites at Y=10, the first eight take 8 dots each from dot 65, so the
    // ninth's Y is read at dot 129 and the flag rises on the following dot.
    Fixture f;
    f.ppu.write_reg(3, 0);
    for (int i = 0; i < 256; ++i) f.ppu.write_reg(4, (i < 9 * 4 && (i & 3) == 0) ? 10 : (i < 36 ? 0 : 0xFF));
    f.ppu.write_reg(1, 0x18);
    f.tick(2 * kFrameDots);
    while (!(f.ppu.scanline() == 10 && f.ppu.dot() == 130)) f.ppu.tick();  // dots up to 129 done
    CHECK(!f.ppu.sprite_overflow());
    f.ppu.tick();                                                          // dot 130
    CHECK(f.ppu.sprite_overflow());
    while (!(f.ppu.scanline() == 261 && f.ppu.dot() == 2)) f.ppu.tick();
    CHECK(!f.ppu.sprite_overflow());  // cleared at the end of vblank, and not raised again
    f.tick(10 * 341);
    CHECK(!f.ppu.sprite_overflow());
  }

  // --- save state round trip ---
  {
    Fixture f;
    f.set_addr(0x2000);
    f.ppu.write_reg(7, 0x42);
    f.tick(1000);
    std::vector<u8> buf;
    {
      Archive ar(buf, Archive::Mode::Save);
      f.ppu.serialize(ar);
    }
    Fixture g;
    Archive ar(buf, Archive::Mode::Load);
    g.ppu.serialize(ar);
    CHECK(ar.ok());
    CHECK_EQ(ar.remaining(), 0);
    CHECK_EQ(g.ppu.scanline(), f.ppu.scanline());
    CHECK_EQ(g.ppu.dot(), f.ppu.dot());
    g.set_addr(0x2000);
    rd7(g.ppu);
    CHECK_EQ(rd7(g.ppu), 0x42);
  }

  // --- sprite pattern fetches happen at their hardware dots (MMC3 IRQ timing depends on it):
  // each of the 8 slots in dots 257-320 is NT, NT, pattern low (dot +4), pattern high (dot +6) ---
  {
    CartData cd;
    cd.chr_ram.resize(0x2000);
    AddressProbe probe(cd);
    Ppu ppu;
    probe.ppu = &ppu;
    ppu.attach(&probe);
    ppu.power_on();
    ppu.write_reg(3, 0);
    const u8 sprite0[4] = {5, 0x42, 0x00, 0x10};  // Y=5 (lines 6-13), tile $42
    for (int i = 0; i < 256; ++i) ppu.write_reg(4, i < 4 ? sprite0[i] : 0xFF);
    ppu.write_reg(0, 0x08);  // sprites from $1000, background from $0000
    ppu.write_reg(1, 0x18);
    for (int i = 0; i < 2 * kFrameDots; ++i) ppu.tick();
    probe.log.clear();
    for (int i = 0; i < kFrameDots; ++i) ppu.tick();
    std::vector<AddressProbe::Access> line;
    for (const auto& a : probe.log)
      if (a.line == 10 && a.dot >= 257 && a.dot <= 320) line.push_back(a);
    CHECK_EQ(line.size(), 32u);
    for (size_t i = 0; i < line.size() && i < 32; ++i) {
      const int slot = static_cast<int>(i / 4), k = static_cast<int>(i % 4);
      CHECK_EQ(line[i].dot, 257 + slot * 8 + k * 2);
      if (k < 2) {
        CHECK_EQ(line[i].addr & 0xF000, 0x2000);  // garbage nametable fetch
      } else {
        // these fetches are for line 11: slot 0 holds sprite 0, row 11 - 6 = 5 of tile $42;
        // empty slots fetch tile $FF
        const int low = slot == 0 ? 0x1000 + 0x42 * 16 + 5 : 0x1FF0;
        CHECK_EQ(line[i].addr, (k == 2 ? low : low + 8));
      }
    }
  }
  // --- the palette: NTSC signal levels decoded (tools/gen_palette.py) ---
  {
    // Greys follow the 2C02's luma levels: $00 at 40%, $10 at 68%, $20/$30 white, $2D 30%.
    CHECK_EQ(Ppu::palette_rgb(0x00), 0x666666u);
    CHECK_EQ(Ppu::palette_rgb(0x10), 0xAEAEAEu);
    CHECK_EQ(Ppu::palette_rgb(0x20), 0xFFFFFFu);
    CHECK_EQ(Ppu::palette_rgb(0x30), 0xFFFFFFu);
    CHECK_EQ(Ppu::palette_rgb(0x2D), 0x4E4E4Eu);
    for (u8 c : {0x0D, 0x0E, 0x0F, 0x1D, 0x1E, 0x3F}) CHECK_EQ(Ppu::palette_rgb(c), 0u);
    // Hues: $x1 blue, $x6 red, $xA green.
    auto r = [](u32 v) { return (v >> 16) & 0xFF; };
    auto g = [](u32 v) { return (v >> 8) & 0xFF; };
    auto b = [](u32 v) { return v & 0xFF; };
    const u32 blue = Ppu::palette_rgb(0x11), red = Ppu::palette_rgb(0x16), green = Ppu::palette_rgb(0x2A);
    CHECK(b(blue) > r(blue) && b(blue) > g(blue));
    CHECK(r(red) > g(red) && r(red) > b(red));
    CHECK(g(green) > r(green) && g(green) > b(green));
    // Emphasis darkens the other two primaries: white tints toward the emphasised one.
    const u32 er = Ppu::palette_rgb(0x30, 1), eg = Ppu::palette_rgb(0x30, 2), eb = Ppu::palette_rgb(0x30, 4);
    CHECK(r(er) > g(er) && r(er) > b(er));
    CHECK(g(eg) > r(eg) && g(eg) > b(eg));
    CHECK(b(eb) > r(eb) && b(eb) > g(eb));
    const u32 all = Ppu::palette_rgb(0x20, 7);  // all three: a uniformly darker grey
    CHECK(r(all) == g(all) && g(all) == b(all) && r(all) < 0xFF && r(all) > 0x80);
  }
  return test_exit_code("ppu_test");
}
