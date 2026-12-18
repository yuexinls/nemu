// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SNES picture, pixel by pixel, on hand-made scenes: backgrounds (tiles,
// palettes, flips, scrolling, the one-line offset, offset-per-tile, mosaic),
// layer priorities, sprites (sizes, flips, wrapping, the OAM-order rule, the
// 32-sprite and 34-sliver limits), windows, colour math, brightness, Mode 7,
// hires, interlace, a change in the middle of a line, and save states.
//
// Most scenes are set up between frames by writing the PPU's registers
// directly (the CPU sits in a loop); the mid-line test uses a real IRQ.
#include <chrono>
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

u16 bgr(int r, int g, int b) { return static_cast<u16>(r | g << 5 | b << 10); }

u32 rgb(u16 c, int brightness = 15) {
  auto ch = [&](int v) { return static_cast<u32>(((v << 3) | (v >> 2)) * (brightness + 1) / 16); };
  return ch(c & 31) << 16 | ch((c >> 5) & 31) << 8 | ch((c >> 10) & 31);
}

struct Screen {
  std::unique_ptr<Snes> s = std::make_unique<Snes>();
  std::vector<u8> high = std::vector<u8>(32, 0);  // OAM high table (our copy)
  u8 inidisp = 0x80;  // what show() last set

  explicit Screen(RomBuilder* custom = nullptr) {
    RomBuilder b;
    if (!custom) {
      b.native();
      b.loop();
    }
    std::string error;
    CHECK(s->load((custom ? *custom : b).rom, error));
    for (int n = 0; n < 128; ++n) sprite(n, 0, 0xF0, 0, 0);  // all off screen
  }
  void w(u8 reg, u8 v) { s->write_b(reg, v); }
  void w16(u8 reg, u16 v) {  // the scroll registers' write-twice form
    w(reg, static_cast<u8>(v));
    w(reg, static_cast<u8>(v >> 8));
  }
  // VRAM takes writes only in vblank or forced blank: between frames the beam
  // is on line 0, so force blank for the moment.
  void vram(u16 addr, const std::vector<u16>& words) {
    w(0x00, 0x80);
    w(0x15, 0x80);
    w(0x16, static_cast<u8>(addr));
    w(0x17, static_cast<u8>(addr >> 8));
    for (u16 v : words) {
      w(0x18, static_cast<u8>(v));
      w(0x19, static_cast<u8>(v >> 8));
    }
    w(0x00, inidisp);
  }
  void color(u8 index, u16 c) {
    w(0x21, index);
    w(0x22, static_cast<u8>(c));
    w(0x22, static_cast<u8>(c >> 8));
  }
  // A tile from rows of hex digits (colour indices), at a word address.
  void tile(u16 addr, int bpp, const std::vector<std::string>& rows) {
    std::vector<u16> words(static_cast<size_t>(bpp * 4), 0);
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) {
        const int v = std::stoi(std::string(1, rows[static_cast<size_t>(y)][static_cast<size_t>(x)]), nullptr, 16);
        for (int p = 0; p < bpp; ++p)
          if (v & (1 << p)) words[static_cast<size_t>((p >> 1) * 8 + y)] |= static_cast<u16>((0x80 >> x) << ((p & 1) * 8));
      }
    vram(addr, words);
  }
  void solid(u16 addr, int bpp, int v) {
    const char c = "0123456789ABCDEF"[v];
    tile(addr, bpp, std::vector<std::string>(8, std::string(8, c)));
  }
  // (OAM, too, is the PPU's while it draws, line 0 included: force blank.)
  void sprite(int n, int x, int y, u8 chr, u8 attr, bool large = false) {
    w(0x00, 0x80);
    w(0x02, static_cast<u8>(n * 2));
    w(0x03, static_cast<u8>((n * 2) >> 8));
    w(0x04, static_cast<u8>(x));
    w(0x04, static_cast<u8>(y));
    w(0x04, chr);
    w(0x04, attr);
    u8& h = high[static_cast<size_t>(n >> 2)];
    const int shift = (n & 3) * 2;
    h = static_cast<u8>((h & ~(3 << shift)) | (((x >> 8) & 1) | (large ? 2 : 0)) << shift);
    w(0x02, 0x00);
    w(0x03, 0x01);
    for (u8 b : high) w(0x04, b);
    w(0x02, 0);
    w(0x03, 0);
    w(0x00, inidisp);
  }
  void show(int brightness = 15) { w(0x00, inidisp = static_cast<u8>(brightness)); }
  void frame() { s->run_frame(); }
  const Ppu& ppu() const { return s->ppu(); }
  u32 px(int x, int y) const { return ppu().frame()[y * ppu().frame_width() + x]; }
};

// The common scene: Mode 1, BG1 map at $0400, BG1 tiles at $1000 (4 bpp),
// BG3 map at $0800, BG3 tiles at $2000 (2 bpp), sprites at $4000.
void mode1(Screen& s) {
  s.w(0x05, 0x01);  // BGMODE 1
  s.w(0x07, 0x04);  // BG1SC: map $0400, 32x32
  s.w(0x09, 0x08);  // BG3SC: map $0800
  s.w(0x0B, 0x01);  // BG12NBA: BG1 tiles $1000
  s.w(0x0C, 0x02);  // BG34NBA: BG3 tiles $2000
  s.w(0x01, 0x02);  // OBSEL: sprite tiles $4000, 8x8 / 16x16
  s.color(0, bgr(4, 4, 4));
}

}  // namespace

int main(int, char**) {
  // --- a BG tile: palette, rows, the one-line offset, flips, scrolling ---
  {
    Screen s;
    mode1(s);
    s.tile(0x1000 + 16, 4, {"11111111", "22222222", "33333330", "33333330", "33333330", "33333330", "33333330", "33333330"});
    s.color(33, bgr(31, 0, 0));
    s.color(34, bgr(0, 31, 0));
    s.color(35, bgr(0, 0, 31));
    s.vram(0x0400, {0x0801, 0x4801});  // (0,0): tile 1 palette 2; (1,0): the same, flipped horizontally
    s.w(0x2C, 0x01);
    s.show();
    s.frame();
    CHECK_EQ(s.ppu().frame_width(), 256);
    CHECK_EQ(s.ppu().frame_height(), 224);
    // With VOFS 0 the first line shows the map's line 1 (the PPU's own offset).
    CHECK_EQ(s.px(0, 0), rgb(bgr(0, 31, 0)));
    CHECK_EQ(s.px(6, 1), rgb(bgr(0, 0, 31)));
    CHECK_EQ(s.px(7, 1), rgb(bgr(4, 4, 4)));     // colour 0: transparent (backdrop)
    CHECK_EQ(s.px(8, 1), rgb(bgr(4, 4, 4)));     // flipped: the transparent pixel comes first
    CHECK_EQ(s.px(9, 1), rgb(bgr(0, 0, 31)));
    CHECK_EQ(s.px(16, 1), rgb(bgr(4, 4, 4)));    // empty map entry: tile 0 (blank)
    CHECK_EQ(s.px(0, 7), rgb(bgr(4, 4, 4)));     // line 8 is the next tile row
    s.w16(0x0E, 0x3FF);  // VOFS -1: line 0 at the top
    s.w16(0x0D, 3);      // HOFS 3
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(4, 2), rgb(bgr(4, 4, 4)));     // x 4+3 = 7: transparent
    CHECK_EQ(s.px(3, 2), rgb(bgr(0, 0, 31)));
    CHECK_EQ(s.px(5, 2), rgb(bgr(4, 4, 4)));     // x 8: the flipped tile's transparent pixel
    // Vertical flip.
    s.vram(0x0400, {0x8801});
    s.w16(0x0D, 0);
    s.frame();
    CHECK_EQ(s.px(0, 7), rgb(bgr(31, 0, 0)));  // the tile's row 0, now at the bottom
    CHECK_EQ(s.px(0, 6), rgb(bgr(0, 31, 0)));
  }

  // --- 16x16 tiles and 64-wide maps ---
  {
    Screen s;
    mode1(s);
    s.w(0x05, 0x11);  // BG1 16x16
    s.w(0x07, 0x05);  // 64x32
    s.solid(0x1000 + 16 * 2, 4, 1);  // tiles 2, 3, 18, 19 make the 16x16 tile 2
    s.solid(0x1000 + 16 * 3, 4, 2);
    s.solid(0x1000 + 16 * 18, 4, 3);
    s.solid(0x1000 + 16 * 19, 4, 4);
    for (int i = 1; i <= 4; ++i) s.color(static_cast<u8>(i), bgr(i * 7, 0, 0));
    s.vram(0x0400, {0x0002});
    s.vram(0x0800, {0x0002});  // the second 32x32 screen (x 512)
    s.w(0x2C, 0x01);
    s.w16(0x0E, 0x3FF);
    s.show();
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(7, 0, 0)));
    CHECK_EQ(s.px(8, 0), rgb(bgr(14, 0, 0)));
    CHECK_EQ(s.px(0, 8), rgb(bgr(21, 0, 0)));
    CHECK_EQ(s.px(15, 15), rgb(bgr(28, 0, 0)));
    CHECK_EQ(s.px(16, 0), rgb(bgr(4, 4, 4)));
    s.w16(0x0D, 512);  // the second screen
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(7, 0, 0)));
    s.w16(0x0D, 1024 - 4);  // wraps at 1024
    s.frame();
    CHECK_EQ(s.px(4, 0), rgb(bgr(7, 0, 0)));
    CHECK_EQ(s.px(3, 0), rgb(bgr(4, 4, 4)));
  }

  // --- priorities: BG3's high tiles on top (BGMODE bit 3), sprites between ---
  {
    Screen s;
    mode1(s);
    s.solid(0x1000 + 16, 4, 1);
    s.solid(0x2000 + 8, 2, 1);
    s.solid(0x4000 + 16, 4, 1);
    s.color(1, bgr(31, 0, 0));       // BG1: palette 0, colour 1
    s.color(5, bgr(0, 31, 0));       // BG3 (2 bpp): palette 1, colour 1
    s.color(129, bgr(0, 0, 31));     // sprites: palette 0, colour 1
    s.vram(0x0400, {0x0001, 0x2001, 0x0001});  // BG1: low, high, low
    s.vram(0x0800, {0x2401, 0x2401, 0x0401});  // BG3: high, high, low
    s.w(0x2C, 0x05);
    s.w16(0x0E, 0x3FF);
    s.w16(0x12, 0x3FF);
    s.show();
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(31, 0, 0)));   // BG1 low over BG3 high (bit 3 off)
    s.w(0x05, 0x09);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(0, 31, 0)));   // BG3 high over everything
    CHECK_EQ(s.px(8, 0), rgb(bgr(0, 31, 0)));
    CHECK_EQ(s.px(16, 0), rgb(bgr(31, 0, 0)));  // BG3 low stays under BG1
    // A sprite of priority 2 sits under BG1's high tiles but over its low ones.
    s.w(0x05, 0x01);
    s.w(0x2C, 0x11);
    s.sprite(0, 0, 0xFF, 1, 0x20);   // Y -1: lines 0-7 (as the row of the line before)
    s.sprite(1, 8, 0xFF, 1, 0x20);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(0, 0, 31)));
    CHECK_EQ(s.px(8, 0), rgb(bgr(31, 0, 0)));
  }

  // --- sprites: position, size, flips, wrap, OAM order beats priority ---
  {
    Screen s;
    mode1(s);
    s.tile(0x4000 + 16, 4, {"12000000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000003"});
    s.solid(0x4000 + 16 * 2, 4, 4);
    s.solid(0x4000 + 16 * 3, 4, 5);
    s.solid(0x4000 + 16 * 18, 4, 6);
    s.solid(0x4000 + 16 * 19, 4, 7);
    for (int i = 1; i <= 7; ++i) s.color(static_cast<u8>(128 + i), bgr(i * 4, 31 - i * 4, 0));
    s.color(128 + 16 + 3, bgr(31, 31, 31));  // palette 1, colour 3
    s.w(0x2C, 0x10);
    s.sprite(0, 10, 20, 1, 0x00);
    s.sprite(1, 30, 20, 1, 0x40);          // horizontal flip
    s.sprite(2, 50, 20, 1, 0x80);          // vertical flip
    s.sprite(3, 70, 20, 2, 0x00, true);    // 16x16: tiles 2, 3, 18, 19
    s.sprite(4, 508, 40, 1, 0x02);         // X -4: wraps, palette 1
    s.show();
    s.frame();
    CHECK_EQ(s.px(10, 20), rgb(bgr(4, 27, 0)));    // Y 20 shows from line 21 = row 20
    CHECK_EQ(s.px(11, 20), rgb(bgr(8, 23, 0)));
    CHECK_EQ(s.px(12, 20), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(17, 27), rgb(bgr(12, 19, 0)));
    CHECK_EQ(s.px(37, 20), rgb(bgr(4, 27, 0)));    // flipped
    CHECK_EQ(s.px(30, 27), rgb(bgr(12, 19, 0)));
    CHECK_EQ(s.px(50, 27), rgb(bgr(4, 27, 0)));
    CHECK_EQ(s.px(57, 20), rgb(bgr(12, 19, 0)));
    CHECK_EQ(s.px(70, 20), rgb(bgr(16, 15, 0)));   // 16x16 quadrants
    CHECK_EQ(s.px(78, 20), rgb(bgr(20, 11, 0)));
    CHECK_EQ(s.px(70, 28), rgb(bgr(24, 7, 0)));
    CHECK_EQ(s.px(85, 35), rgb(bgr(28, 3, 0)));
    CHECK_EQ(s.px(86, 20), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(0, 47), rgb(bgr(4, 4, 4)));      // wrapped sprite's columns 4-7: pixel 7 is colour 3
    CHECK_EQ(s.px(3, 47), rgb(bgr(31, 31, 31)));
    CHECK_EQ(s.px(255, 40), rgb(bgr(4, 4, 4)));
    // Sprite 5 (priority 0) on top of sprite 6 (priority 3), both over BG1 low:
    // sprite 5 wins among sprites, then loses to BG1, so sprite 6 is hidden too.
    s.solid(0x1000 + 16, 4, 1);
    s.color(1, bgr(31, 0, 0));
    s.vram(0x0400, {0x0001});
    s.w16(0x0E, 0x3FF);
    s.w(0x2C, 0x11);
    s.sprite(5, 0, 0xFF, 3, 0x00);
    s.sprite(6, 0, 0xFF, 3, 0x30);
    s.sprite(7, 8, 0xFF, 3, 0x30);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(8, 0), rgb(bgr(20, 11, 0)));
    // OAMADD's priority bit rotates which sprite is "first".
    s.w(0x02, 12);  // word 12: sprite 6
    s.w(0x03, 0x80);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(20, 11, 0)));
  }

  // --- the per-line limits: 32 sprites (range over), 34 slivers (time over) ---
  {
    Screen s;
    mode1(s);
    s.solid(0x4000 + 16, 4, 1);
    s.color(129, bgr(31, 31, 0));
    s.w(0x2C, 0x10);
    for (int n = 0; n < 33; ++n) s.sprite(n, n * 7, 100, 1, 0x00);
    s.show();
    // STAT77's flags hold until the end of vblank: read them in vblank.
    auto stat77_in_vblank = [&] {
      while (s.s->cpu().vcounter() != 230) s.s->cpu().core().step();
      return s.s->read_b(0x3E, 0) & 0xC0;
    };
    s.frame();
    CHECK_EQ(stat77_in_vblank(), 0x40);  // range over only (32 x 1 sliver)
    s.frame();
    CHECK_EQ(s.s->read_b(0x3E, 0) & 0xC0, 0x00);  // (cleared as vblank ended)
    CHECK_EQ(s.px(31 * 7, 100), rgb(bgr(31, 31, 0)));
    CHECK_EQ(s.px(32 * 7 + 7, 100), rgb(bgr(4, 4, 4)));  // the 33rd is not drawn
    for (int n = 0; n < 128; ++n) s.sprite(n, 0, 0xF0, 0, 0);
    for (int n = 0; n < 18; ++n) s.sprite(n, n * 14, 100, 1, 0x00, true);  // 16 wide: 36 slivers
    s.frame();
    CHECK_EQ(stat77_in_vblank(), 0x80);
    s.frame();
    // Slivers are fetched last sprite first: the first sprite's are the ones lost.
    CHECK_EQ(s.px(17 * 14, 100), rgb(bgr(31, 31, 0)));
    CHECK_EQ(s.px(14, 100), rgb(bgr(31, 31, 0)));
    CHECK_EQ(s.px(0, 100), rgb(bgr(4, 4, 4)));
  }

  // --- windows ---
  {
    Screen s;
    mode1(s);
    s.solid(0x1000 + 16, 4, 1);
    s.color(1, bgr(31, 0, 0));
    std::vector<u16> map(32 * 32, 0x0001);
    s.vram(0x0400, map);
    s.w(0x2C, 0x01);
    s.w(0x2E, 0x01);  // TMW: BG1 masked by its window
    s.w(0x26, 50);
    s.w(0x27, 100);
    s.w(0x23, 0x02);  // BG1: window 1, inside
    s.show();
    s.frame();
    CHECK_EQ(s.px(49, 10), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(50, 10), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(100, 10), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(101, 10), rgb(bgr(31, 0, 0)));
    s.w(0x23, 0x03);  // inverted
    s.frame();
    CHECK_EQ(s.px(49, 10), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(75, 10), rgb(bgr(31, 0, 0)));
    s.w(0x28, 90);    // window 2: 90-120, ANDed with window 1 (not inverted)
    s.w(0x29, 120);
    s.w(0x23, 0x0A);
    s.w(0x2A, 0x01);
    s.frame();
    CHECK_EQ(s.px(80, 10), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(95, 10), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(110, 10), rgb(bgr(31, 0, 0)));
    s.w(0x2A, 0x02);  // XOR
    s.frame();
    CHECK_EQ(s.px(80, 10), rgb(bgr(4, 4, 4)));
    CHECK_EQ(s.px(95, 10), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(110, 10), rgb(bgr(4, 4, 4)));
    s.w(0x2E, 0x00);  // window off for the main screen
    s.frame();
    CHECK_EQ(s.px(95, 10), rgb(bgr(31, 0, 0)));
  }

  // --- colour math and brightness ---
  {
    Screen s;
    mode1(s);
    s.solid(0x1000 + 16, 4, 1);
    s.color(0, bgr(5, 10, 20));
    s.color(1, bgr(20, 0, 0));
    s.vram(0x0400, {0x0001});
    s.w16(0x0E, 0x3FF);
    s.w(0x32, 0x20 | 10);  // fixed colour R 10
    s.w(0x32, 0x40 | 4);   // G 4
    s.w(0x32, 0x80 | 15);  // B 15
    s.w(0x31, 0x20);       // add to the backdrop
    s.show();
    s.frame();
    CHECK_EQ(s.px(100, 10), rgb(bgr(15, 14, 31)));  // (B clamps at 31)
    s.w(0x31, 0x60);  // half
    s.frame();
    CHECK_EQ(s.px(100, 10), rgb(bgr(7, 7, 17)));
    s.w(0x31, 0xA0);  // subtract
    s.frame();
    CHECK_EQ(s.px(100, 10), rgb(bgr(0, 6, 5)));
    // The sub screen: BG1 there; the main screen's backdrop gets it added.
    s.w(0x2D, 0x01);
    s.w(0x30, 0x02);
    s.w(0x31, 0x60);  // add, half
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(12, 5, 10)));      // (5+20)/2, 10/2, 20/2
    CHECK_EQ(s.px(100, 10), rgb(bgr(15, 14, 31)));  // sub backdrop: the fixed colour, not halved
    // Clip to black (always): black + sub, never halved.
    s.w(0x30, 0xC2);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(20, 0, 0)));
    // Prevent math everywhere: just the (clipped) main screen.
    s.w(0x30, 0xF2);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(0));
    // A layer without its CGADSUB bit is left alone.
    s.w(0x30, 0x02);
    s.w(0x2C, 0x01);
    s.w(0x2D, 0x00);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(20, 0, 0)));
    s.w(0x31, 0x61);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(30, 4, 15)));  // sub screen empty: + the fixed colour, unhalved
    // Brightness.
    s.w(0x31, 0x00);
    s.show(7);
    s.frame();
    CHECK_EQ(s.px(0, 0), rgb(bgr(20, 0, 0), 7));
    s.w(0x00, 0x8F);  // forced blank: black
    s.frame();
    CHECK_EQ(s.px(0, 0), 0u);
  }

  // --- mosaic ---
  {
    Screen s;
    mode1(s);
    s.tile(0x1000 + 16, 4, {"12341234", "56785678", "12341234", "56785678", "12341234", "56785678", "12341234", "56785678"});
    for (int i = 1; i <= 8; ++i) s.color(static_cast<u8>(i), bgr(i * 3, 0, 0));
    std::vector<u16> map(32 * 32, 0x0001);
    s.vram(0x0400, map);
    s.w(0x2C, 0x01);
    s.w(0x06, 0x31);  // 4x4 blocks on BG1
    s.show();
    s.frame();
    // Blocks start at x 0 and at line 1 (whose map row is 1: colours 5-8).
    for (int x = 0; x < 4; ++x)
      for (int y = 0; y < 4; ++y) CHECK_EQ(s.px(x, y), rgb(bgr(15, 0, 0)));
    CHECK_EQ(s.px(4, 0), rgb(bgr(15, 0, 0)));     // x 4: colour 5 again
    CHECK_EQ(s.px(0, 4), rgb(bgr(15, 0, 0)));     // line 5: map row 5 (5-8)
    s.w(0x06, 0x00);
    s.frame();
    CHECK_EQ(s.px(1, 0), rgb(bgr(18, 0, 0)));
  }

  // --- offset-per-tile (Mode 2) ---
  {
    Screen s;
    s.w(0x05, 0x02);
    s.w(0x07, 0x04);
    s.w(0x09, 0x08);
    s.w(0x0B, 0x01);
    for (int i = 1; i <= 4; ++i) {
      s.solid(static_cast<u16>(0x1000 + 16 * i), 4, i);
      s.color(static_cast<u8>(i), bgr(i * 7, 0, 0));
    }
    std::vector<u16> row(32);
    for (int c = 0; c < 32; ++c) row[static_cast<size_t>(c)] = static_cast<u16>(1 + (c & 3));
    for (int r = 0; r < 32; ++r) s.vram(static_cast<u16>(0x0400 + r * 32), row);
    s.vram(0x0800, {0x2000 | 16, 0x0000});  // column 1: H offset 16 for BG1; column 2: none
    s.vram(0x0820, {0x0000, 0x0000});       // (V offsets: none)
    s.w(0x2C, 0x01);
    s.show();
    s.frame();
    CHECK_EQ(s.px(0, 10), rgb(bgr(7, 0, 0)));    // column 0: never affected
    CHECK_EQ(s.px(8, 10), rgb(bgr(28, 0, 0)));   // column 1 + 16 pixels: map column 3
    CHECK_EQ(s.px(16, 10), rgb(bgr(21, 0, 0)));  // column 2: as scrolled
    s.vram(0x0800, {0x4000 | 16});  // valid for BG2 only: BG1 ignores it
    s.frame();
    CHECK_EQ(s.px(8, 10), rgb(bgr(14, 0, 0)));
  }

  // --- Mode 7: identity, flips, outside the map ---
  {
    Screen s;
    s.w(0x05, 0x07);
    s.w(0x1B, 0x00); s.w(0x1B, 0x01);  // A = 1.0
    s.w(0x1C, 0x00); s.w(0x1C, 0x00);
    s.w(0x1D, 0x00); s.w(0x1D, 0x00);
    s.w(0x1E, 0x00); s.w(0x1E, 0x01);  // D = 1.0
    // Map (0,0): tile 1. Tile 1's pixels: x + 8y + 1 (colours 1-64).
    s.w(0x00, 0x80);
    s.w(0x15, 0x00);  // low bytes: the map
    s.w(0x16, 0x00); s.w(0x17, 0x00);
    s.w(0x18, 0x01);
    s.w(0x15, 0x80);  // high bytes: the pixels
    s.w(0x16, 0x40); s.w(0x17, 0x00);
    for (int i = 0; i < 64; ++i) s.w(0x19, static_cast<u8>(i + 1));
    for (int i = 1; i <= 64; ++i) s.color(static_cast<u8>(i), bgr(i & 31, i >> 5, 0));
    s.w(0x2C, 0x01);
    s.show();  // (also ends the forced blank)
    s.frame();
    CHECK_EQ(s.px(3, 0), rgb(bgr((3 + 8 + 1) & 31, 0, 0)));  // line 1: map row 1
    CHECK_EQ(s.px(7, 6), rgb(bgr((7 + 56 + 1) & 31, (7 + 56 + 1) >> 5, 0)));
    CHECK_EQ(s.px(8, 0), 0u);  // map (1,0): tile 0, whose pixels are 0 (transparent: the black backdrop)
    s.w(0x1A, 0x80);  // outside the 1024x1024 map: transparent
    s.w(0x0D, 0x00); s.w(0x0D, 0x1F);  // M7HOFS -256... (13-bit) moves the view left of the map
    s.frame();
    CHECK_EQ(s.px(3, 0), 0u);
    s.w(0x1A, 0x00);  // wrap again
    s.w(0x0D, 0x00); s.w(0x0D, 0x00);
    s.w(0x1A, 0x01);  // horizontal flip: x 255 shows map x 0
    s.frame();
    CHECK_EQ(s.px(255, 0), rgb(bgr(9, 0, 0)));
  }

  // --- hires (Mode 5) and interlace ---
  {
    Screen s;
    s.w(0x05, 0x05);
    s.w(0x07, 0x04);
    s.w(0x0B, 0x01);
    s.solid(0x1000 + 16, 4, 1);  // tiles 1 and 2 side by side make one 16-wide tile
    s.solid(0x1000 + 32, 4, 2);
    s.color(1, bgr(31, 0, 0));
    s.color(2, bgr(0, 31, 0));
    s.vram(0x0400, {0x0001});
    s.w(0x2C, 0x01);
    s.w(0x2D, 0x01);
    s.show();
    s.frame();
    CHECK_EQ(s.ppu().frame_width(), 512);
    CHECK_EQ(s.px(0, 0), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(7, 0), rgb(bgr(31, 0, 0)));
    CHECK_EQ(s.px(8, 0), rgb(bgr(0, 31, 0)));   // 512-pixel resolution: tile 2 from x 8
    CHECK_EQ(s.px(15, 0), rgb(bgr(0, 31, 0)));
    CHECK_EQ(s.px(16, 0), 0u);
    s.w(0x33, 0x01);  // interlace: 448 lines (the fields woven)
    s.frame();
    s.frame();
    CHECK_EQ(s.ppu().frame_height(), 448);
    CHECK_EQ(s.ppu().frame_lines(), 224);
    s.w(0x05, 0x01);
    s.w(0x33, 0x00);
    s.frame();
    s.frame();
    CHECK_EQ(s.ppu().frame_width(), 256);
    CHECK_EQ(s.ppu().frame_height(), 224);
  }

  // --- a change in the middle of a line (an H/V IRQ writes the backdrop) ---
  {
    RomBuilder b;
    b.native();
    b.code({0xA9, 100, 0x8D, 0x09, 0x42, 0x9C, 0x0A, 0x42});  // VTIME 100
    b.code({0xA9, 128, 0x8D, 0x07, 0x42, 0x9C, 0x08, 0x42});  // HTIME 128
    b.sta(0x4200, 0xB0);                                     // NMI + H/V IRQ
    b.code({0x58});                                          // CLI
    b.loop();
    b.org(0x9000);  // NMI: backdrop blue
    b.code({0x9C, 0x21, 0x21, 0xA9, 0x00, 0x8D, 0x22, 0x21, 0xA9, 0x7C, 0x8D, 0x22, 0x21, 0x40});
    b.org(0x9100);  // IRQ: backdrop red
    b.code({0xAD, 0x11, 0x42, 0x9C, 0x21, 0x21, 0xA9, 0x1F, 0x8D, 0x22, 0x21, 0x9C, 0x22, 0x21, 0x40});
    Screen s(&b);
    s.show();
    s.frame();
    s.frame();
    s.frame();
    const u32 blue = rgb(bgr(0, 0, 31)), red = rgb(bgr(31, 0, 0));
    CHECK_EQ(s.px(0, 98), blue);
    CHECK_EQ(s.px(255, 98), blue);
    CHECK_EQ(s.px(0, 99), blue);    // line 100: blue until the IRQ's write...
    CHECK_EQ(s.px(255, 99), red);   // ...red after it
    int edge = 0;
    while (edge < 256 && s.px(edge, 99) == blue) ++edge;
    std::printf("mid-line write lands at pixel %d\n", edge);
    CHECK(edge > 128 && edge < 200);
    CHECK_EQ(s.px(0, 100), red);
  }

  // --- while the PPU draws, CGRAM and OAM accesses go where the PPU is reading ---
  auto irq_rom = [](std::initializer_list<u8> handler, bool nmi_blank) {
    RomBuilder b;
    b.native();
    b.code({0xA9, 100, 0x8D, 0x09, 0x42, 0x9C, 0x0A, 0x42});  // VTIME 100
    b.code({0xA9, 128, 0x8D, 0x07, 0x42, 0x9C, 0x08, 0x42});  // HTIME 128
    b.sta(0x4200, 0xB0);                                     // NMI + H/V IRQ
    b.code({0x58});                                          // CLI
    b.loop();
    b.org(0x9000);  // NMI: forced blank again (or nothing)
    if (nmi_blank) b.code({0xA9, 0x8F, 0x8D, 0x00, 0x21});
    b.code({0x40});
    b.org(0x9100);  // IRQ
    b.code({0xAD, 0x11, 0x42});
    b.code(handler);
    b.code({0x40});
    return b;
  };
  {  // a CGRAM write mid-line lands on the colour being drawn (BG1's index 1), not on 5
    RomBuilder b = irq_rom({0xA9, 0x05, 0x8D, 0x21, 0x21, 0xA9, 0xE0, 0x8D, 0x22, 0x21, 0xA9, 0x03, 0x8D, 0x22, 0x21}, false);
    Screen s(&b);
    mode1(s);
    s.solid(0x1000 + 16, 4, 1);
    s.color(1, bgr(31, 0, 0));
    s.vram(0x0400, std::vector<u16>(32 * 32, 0x0001));
    s.w(0x2C, 0x01);
    s.show();
    s.frame();
    s.frame();
    CHECK_EQ(s.ppu().cgram()[1], bgr(0, 31, 0));
    CHECK_EQ(s.ppu().cgram()[5], 0);
    s.frame();
    CHECK_EQ(s.px(10, 10), rgb(bgr(0, 31, 0)));
    // In forced blank (or vblank) the address is the CPU's again.
    s.w(0x00, 0x80);
    s.color(5, bgr(0, 0, 31));
    CHECK_EQ(s.ppu().cgram()[5], bgr(0, 0, 31));
  }
  {  // an OAM write mid-line lands on the sprite being evaluated, not on sprite 0
    RomBuilder b = irq_rom({0x9C, 0x02, 0x21, 0x9C, 0x03, 0x21, 0xA9, 0x11, 0x8D, 0x04, 0x21, 0xA9, 0x22, 0x8D, 0x04, 0x21}, false);
    Screen s(&b);
    s.show();
    s.frame();
    CHECK(s.ppu().oam()[0] != 0x11);
    int found = -1;
    for (int i = 0; i + 1 < 512; i += 2)
      if (s.ppu().oam()[static_cast<size_t>(i)] == 0x11 && s.ppu().oam()[static_cast<size_t>(i + 1)] == 0x22) found = i;
    std::printf("mid-line OAM write landed at byte %d\n", found);
    CHECK(found > 0);
  }
  {  // the display switched on mid-frame: no sprites on that line or the next
    RomBuilder b = irq_rom({0xA9, 0x0F, 0x8D, 0x00, 0x21}, true);
    Screen s(&b);
    mode1(s);
    s.solid(0x4000 + 16, 4, 1);
    s.color(129, bgr(31, 31, 0));
    s.w(0x2C, 0x10);
    s.sprite(0, 0, 95, 1, 0x00);  // 8x8: lines 96-103 (rows 95-102)
    s.frame();
    s.frame();
    CHECK_EQ(s.px(0, 98), 0u);                       // line 99: still forced blank
    CHECK_EQ(s.px(200, 99), rgb(bgr(4, 4, 4)));      // line 100: on from mid-line, no sprite
    CHECK_EQ(s.px(0, 100), rgb(bgr(4, 4, 4)));       // line 101: evaluated in blank, no sprite
    CHECK_EQ(s.px(0, 101), rgb(bgr(31, 31, 0)));     // line 102: back
  }

  // --- save states: the same pictures afterwards ---
  {
    Screen a;
    mode1(a);
    a.solid(0x1000 + 16, 4, 1);
    a.color(1, bgr(9, 19, 29));
    a.vram(0x0400, {0x0001, 0x0001});
    a.w(0x2C, 0x01);
    a.w(0x31, 0x21);
    a.w(0x32, 0x2F);
    a.show();
    a.frame();
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      a.s->serialize(ar);
    }
    Screen b;
    {
      Archive ar(state, Archive::Mode::Load);
      b.s->serialize(ar);
      CHECK(ar.ok());
    }
    a.frame();
    b.frame();
    bool same = a.ppu().frame_width() == b.ppu().frame_width();
    for (int i = 0; same && i < 256 * 224; ++i) same = a.ppu().frame()[i] == b.ppu().frame()[i];
    CHECK(same);
    CHECK_EQ(b.px(0, 0), rgb(bgr(24, 19, 29)));
  }

  // --- speed: a busy Mode 1 scene ---
  {
    Screen s;
    mode1(s);
    for (int i = 1; i < 16; ++i) s.solid(static_cast<u16>(0x1000 + 16 * i), 4, i);
    std::vector<u16> map(32 * 32);
    for (size_t i = 0; i < map.size(); ++i) map[i] = static_cast<u16>(1 + i % 15);
    s.vram(0x0400, map);
    s.w(0x2C, 0x15);
    for (int n = 0; n < 128; ++n) s.sprite(n, (n * 37) & 255, (n * 13) % 200, 1, 0x30);
    s.show();
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 300; ++i) s.frame();
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("Mode 1 + sprites: %.0f frames/s (with the CPU and the APU)\n", 300 / sec);
  }

  return test_exit_code("snes_ppu_test");
}
