// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Pixel-exact tests of the rendering pipeline, on a synthetic cartridge with
// hand-drawn tiles. (blargg's sprite-hit ROMs only observe the sprite-0 flag;
// they cannot see scrolling, attributes, priority or flips.)
#include <array>

#include "common/archive.h"
#include "common/tests/test_util.h"
#include "nes/core/ppu.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {

// A tile is 8 rows of 8 digits (0-3), split into the two bit planes.
void set_tile(std::vector<u8>& chr, int index, std::array<const char*, 8> rows) {
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x) {
      const int px = rows[y][x] - '0';
      if (px & 1) chr[index * 16 + y] |= static_cast<u8>(0x80 >> x);
      if (px & 2) chr[index * 16 + 8 + y] |= static_cast<u8>(0x80 >> x);
    }
}

std::vector<u8> make_chr() {
  std::vector<u8> chr(8192, 0);
  // 1: vertical stripes 0,1,2,3,0,1,2,3     2: solid colour 3
  // 3: horizontal bands 0,1,2,3,0,1,2,3     4: sprite "12300000" on top, a 3 in the bottom-right corner
  // 5: a 3 in the top-left corner           6: solid colour 1     7: solid colour 2
  set_tile(chr, 1, {"01230123", "01230123", "01230123", "01230123", "01230123", "01230123", "01230123", "01230123"});
  set_tile(chr, 2, {"33333333", "33333333", "33333333", "33333333", "33333333", "33333333", "33333333", "33333333"});
  set_tile(chr, 3, {"00000000", "11111111", "22222222", "33333333", "00000000", "11111111", "22222222", "33333333"});
  set_tile(chr, 4, {"12300000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000003"});
  set_tile(chr, 5, {"30000000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000000", "00000000"});
  set_tile(chr, 6, {"11111111", "11111111", "11111111", "11111111", "11111111", "11111111", "11111111", "11111111"});
  set_tile(chr, 7, {"22222222", "22222222", "22222222", "22222222", "22222222", "22222222", "22222222", "22222222"});
  return chr;
}

// Palette RAM used throughout (index -> colour):
//   backdrop $01;  BG pal0 = $16 $2A $30;  pal1 = $11 $21 $31;  pal2 = $05 $06 $07;  pal3 = $08 $09 $0A
//   sprite pal0 = $12 $22 $32;  pal1 = $14 $24 $34;  pal2 = $17 $27 $37;  pal3 = $18 $28 $38
constexpr u8 kBackdrop = 0x01;

struct Screen {
  std::unique_ptr<Cartridge> cart;
  Ppu ppu;

  explicit Screen(bool vertical_mirroring = false) {
    auto rom = test::make_nrom({0xEA}, 0x8100, 0x8000, 0x8200, {}, make_chr());
    rom[6] = vertical_mirroring ? 1 : 0;
    std::string err;
    cart = Cartridge::load(rom.data(), rom.size(), err);
    ppu.attach(&cart->mapper());
    ppu.power_on();
    vram(0x3F00, {0x01, 0x16, 0x2A, 0x30, 0x01, 0x11, 0x21, 0x31, 0x01, 0x05, 0x06, 0x07, 0x01, 0x08, 0x09, 0x0A,
                  0x01, 0x12, 0x22, 0x32, 0x01, 0x14, 0x24, 0x34, 0x01, 0x17, 0x27, 0x37, 0x01, 0x18, 0x28, 0x38});
  }
  void vram(u16 addr, const std::vector<u8>& bytes) {
    ppu.write_reg(6, addr >> 8);
    ppu.write_reg(6, addr & 0xFF);
    for (u8 b : bytes) ppu.write_reg(7, b);
  }
  // Fills the rest of OAM with $FF (Y=255: off screen) so stray sprites never interfere.
  void oam(const std::vector<u8>& bytes) {
    ppu.write_reg(3, 0);
    for (size_t i = 0; i < 256; ++i) ppu.write_reg(4, i < bytes.size() ? bytes[i] : 0xFF);
  }
  void scroll(u8 x, u8 y, u8 ctrl = 0) {
    ppu.read_reg(2);
    ppu.write_reg(0, ctrl);
    ppu.write_reg(5, x);
    ppu.write_reg(5, y);
  }
  void mask(u8 m) { ppu.write_reg(1, m); }
  void tick_until(u64 frame, int scanline, int dot = 0) {
    while (!(ppu.frame() == frame && ppu.scanline() == scanline && ppu.dot() == dot)) ppu.tick();
  }
  // Runs through frame 0 (which loads v from t at its pre-render line) and then
  // to the end of frame 1's visible area, whose picture is the one inspected.
  void render() { tick_until(1, 241); }
  u32 px(int x, int y) const { return ppu.framebuffer()[y * 256 + x]; }
  static u32 rgb(u8 c) { return Ppu::palette_rgb(c); }
};

constexpr u8 kBoth = 0x1E;  // background + sprites, left 8 pixels shown

}  // namespace

int main(int, char**) {
  // --- background: tile pixels, palettes, attribute quadrants ---
  {
    Screen s;
    s.vram(0x2000, {1, 1, 2, 2});
    s.vram(0x2040, {2, 2, 2, 2});   // tile row 2: solid tiles at x = 0..3 (left half, then right half)
    // Attribute byte: top-left pal 0, top-right pal 1, bottom-left pal 3, bottom-right pal 3.
    s.vram(0x23C0, {static_cast<u8>(0 | (1 << 2) | (3 << 4) | (3 << 6))});
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    const u8 pal0[4] = {kBackdrop, 0x16, 0x2A, 0x30};
    for (int x = 0; x < 8; ++x) {
      CHECK_EQ(s.px(x, 0), Screen::rgb(pal0[x & 3]));
      CHECK_EQ(s.px(x, 7), Screen::rgb(pal0[x & 3]));  // all eight rows identical
    }
    CHECK_EQ(s.px(9, 3), Screen::rgb(0x16));    // second striped tile (pixel 0 is transparent), palette 0
    CHECK_EQ(s.px(16, 0), Screen::rgb(0x31));   // third tile: top-right quadrant, palette 1 colour 3
    CHECK_EQ(s.px(31, 7), Screen::rgb(0x31));
    CHECK_EQ(s.px(32, 0), Screen::rgb(kBackdrop));  // empty nametable entry
    CHECK_EQ(s.px(5, 8), Screen::rgb(kBackdrop));   // second tile row is empty
    // Tile row 2 (lines 16-23) lies in the bottom quadrants: palette 3 -> $0A
    CHECK_EQ(s.px(0, 16), Screen::rgb(0x0A));
    CHECK_EQ(s.px(31, 23), Screen::rgb(0x0A));
    CHECK_EQ(s.px(0, 24), Screen::rgb(kBackdrop));  // tile row 3 is empty
  }
  {
    Screen s;  // the four attribute quadrants of one 32x32 block, one tile each
    s.vram(0x2000, {2});            // (0,0)  top-left
    s.vram(0x2002, {2});            // (2,0)  top-right
    s.vram(0x2040, {2});            // (0,2)  bottom-left
    s.vram(0x2042, {2});            // (2,2)  bottom-right
    s.vram(0x23C0, {static_cast<u8>(0 | (1 << 2) | (2 << 4) | (3 << 6))});
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(0x30));    // palette 0 colour 3
    CHECK_EQ(s.px(16, 0), Screen::rgb(0x31));   // palette 1
    CHECK_EQ(s.px(0, 16), Screen::rgb(0x07));   // palette 2
    CHECK_EQ(s.px(16, 16), Screen::rgb(0x0A));  // palette 3
  }

  // --- scrolling ---
  {
    Screen s;  // fine X
    s.vram(0x2000, {1, 1, 2});
    s.scroll(3, 0);
    s.mask(kBoth);
    s.render();
    const u8 colors[4] = {kBackdrop, 0x16, 0x2A, 0x30};
    for (int x = 0; x < 13; ++x) CHECK_EQ(s.px(x, 0), Screen::rgb(colors[(x + 3) & 3]));
    CHECK_EQ(s.px(13, 0), Screen::rgb(0x30));  // 13 + 3 = 16: the solid tile starts
  }
  {
    Screen s;  // coarse X
    s.vram(0x2000, {1, 1, 2});
    s.scroll(16, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(0x30));
    CHECK_EQ(s.px(7, 0), Screen::rgb(0x30));
    CHECK_EQ(s.px(8, 0), Screen::rgb(kBackdrop));
  }
  {
    Screen s;  // fine + coarse Y: tile 3 repeats its 4-line pattern
    s.vram(0x2000, {3});
    s.vram(0x2020, {3});  // tile row 1; tile row 2 stays empty
    s.scroll(0, 2);
    s.mask(kBoth);
    s.render();
    const u8 colors[4] = {kBackdrop, 0x16, 0x2A, 0x30};
    for (int y = 0; y < 14; ++y) CHECK_EQ(s.px(0, y), Screen::rgb(colors[(y + 2) & 3]));  // crosses tile row 0 -> 1 at line 6
    CHECK_EQ(s.px(0, 14), Screen::rgb(kBackdrop));  // tile row 2 (empty) begins at line 14
    CHECK_EQ(s.px(0, 15), Screen::rgb(kBackdrop));
  }
  {
    Screen s(/*vertical_mirroring=*/true);  // crossing into the second nametable
    s.vram(0x2400, {2});                    // first tile of nametable 1
    s.scroll(248, 0);                       // coarse X = 31
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(kBackdrop));  // last tile of nametable 0: empty
    CHECK_EQ(s.px(8, 0), Screen::rgb(0x30));       // first tile of nametable 1
    CHECK_EQ(s.px(15, 7), Screen::rgb(0x30));
  }
  {
    Screen s;  // vertical wrap: nametable row 29 is the last; the next row comes from the *other* vertical nametable
    s.vram(0x2800, {2});  // first tile of the lower nametable (horizontal mirroring keeps $2000 and $2800 distinct)
    s.scroll(0, 232);     // coarse Y = 29, fine Y = 0
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(kBackdrop));  // row 29 of nametable 0: empty
    CHECK_EQ(s.px(0, 7), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(0, 8), Screen::rgb(0x30));       // wrapped into $2800
    CHECK_EQ(s.px(7, 15), Screen::rgb(0x30));
    CHECK_EQ(s.px(0, 16), Screen::rgb(kBackdrop));
  }
  {
    Screen s;  // PPUCTRL bit 4 selects the background pattern table; $1000 holds no tiles
    s.vram(0x2000, {2});
    s.scroll(0, 0, 0x10);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(kBackdrop));
  }

  // --- masks: left-column clip, greyscale, rendering off ---
  {
    Screen s;
    s.vram(0x2000, {2, 2});
    s.scroll(0, 0);
    s.mask(0x08);  // background on, leftmost 8 pixels hidden
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(7, 5), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(8, 5), Screen::rgb(0x30));
  }
  {
    Screen s;
    s.vram(0x2000, {2});
    s.scroll(0, 0);
    s.mask(kBoth | 0x01);  // greyscale: palette index & $30
    s.render();
    CHECK_EQ(s.px(0, 0), Screen::rgb(0x30));
    CHECK_EQ(s.px(20, 0), Screen::rgb(0x00));  // backdrop $01 -> $00
  }
  for (u8 e = 1; e < 8; ++e) {  // colour emphasis (PPUMASK bits 5-7) picks the tinted palette
    Screen s;
    s.vram(0x2000, {2});
    s.scroll(0, 0);
    s.mask(static_cast<u8>(kBoth | (e << 5)));
    s.render();
    CHECK_EQ(s.px(0, 0), Ppu::palette_rgb(0x30, e));
    CHECK_EQ(s.px(20, 0), Ppu::palette_rgb(kBackdrop, e));
    CHECK(s.px(0, 0) != Screen::rgb(0x30));
  }
  {
    Screen s;
    s.vram(0x2000, {2});
    s.scroll(0, 0);
    s.mask(0x00);
    s.tick_until(1, 241);
    CHECK_EQ(s.px(0, 0), Screen::rgb(kBackdrop));  // rendering off: backdrop only
    // With v inside palette RAM the backdrop becomes that entry ("background palette hack").
    s.ppu.write_reg(6, 0x3F);
    s.ppu.write_reg(6, 0x05);
    s.tick_until(2, 20, 0);
    CHECK_EQ(s.px(10, 10), Screen::rgb(0x11));  // palette RAM entry $05
  }

  // --- sprites: position, palette, transparency, flips ---
  {
    Screen s;
    s.oam({9, 4, 0x02, 20});  // Y=9 -> first line 10; tile 4; sprite palette 2; X=20
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(20, 10), Screen::rgb(0x17));
    CHECK_EQ(s.px(21, 10), Screen::rgb(0x27));
    CHECK_EQ(s.px(22, 10), Screen::rgb(0x37));
    CHECK_EQ(s.px(23, 10), Screen::rgb(kBackdrop));  // transparent pixel
    CHECK_EQ(s.px(27, 17), Screen::rgb(0x37));       // bottom-right pixel
    CHECK_EQ(s.px(20, 9), Screen::rgb(kBackdrop));   // nothing above ...
    CHECK_EQ(s.px(20, 18), Screen::rgb(kBackdrop));  // ... or below
    CHECK_EQ(s.px(19, 10), Screen::rgb(kBackdrop));
  }
  {
    Screen s;
    s.oam({9, 4, 0x42, 20});  // horizontal flip
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(27, 10), Screen::rgb(0x17));
    CHECK_EQ(s.px(26, 10), Screen::rgb(0x27));
    CHECK_EQ(s.px(25, 10), Screen::rgb(0x37));
    CHECK_EQ(s.px(20, 17), Screen::rgb(0x37));
    CHECK_EQ(s.px(20, 10), Screen::rgb(kBackdrop));
  }
  {
    Screen s;
    s.oam({9, 4, 0x82, 20});  // vertical flip
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(20, 17), Screen::rgb(0x17));
    CHECK_EQ(s.px(22, 17), Screen::rgb(0x37));
    CHECK_EQ(s.px(27, 10), Screen::rgb(0x37));
    CHECK_EQ(s.px(20, 10), Screen::rgb(kBackdrop));
  }
  {
    Screen s;
    s.oam({9, 4, 0xC2, 20});  // both flips
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(27, 17), Screen::rgb(0x17));
    CHECK_EQ(s.px(20, 10), Screen::rgb(0x37));  // the bottom-right pixel lands top-left
  }
  {
    Screen s;  // Y = 0 shows from line 1; line 0 never has sprites
    s.oam({0, 6, 0x00, 100});
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(100, 0), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(100, 1), Screen::rgb(0x12));
    CHECK_EQ(s.px(107, 8), Screen::rgb(0x12));
    CHECK_EQ(s.px(100, 9), Screen::rgb(kBackdrop));
  }
  {
    Screen s;  // PPUCTRL bit 3 moves 8x8 sprites to pattern table 1 ($1000), which is empty
    s.oam({9, 6, 0x00, 20});
    s.scroll(0, 0, 0x08);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(20, 10), Screen::rgb(kBackdrop));
  }

  // --- sprite / background priority and sprite-vs-sprite order ---
  {
    Screen s;
    s.vram(0x2022, {2});  // solid BG tile (colour 3) at tile (2,1): x 16..23, y 8..15
    s.oam({8, 6, 0x00, 16,    // OAM 0: in front,  lines 9..16
           8, 6, 0x20, 32});  // OAM 1: behind BG (but over nothing: the BG tile is not here)
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(16, 9), Screen::rgb(0x12));   // front sprite covers the opaque BG
    CHECK_EQ(s.px(23, 15), Screen::rgb(0x12));
    CHECK_EQ(s.px(16, 16), Screen::rgb(0x12));  // and shows over the backdrop below it
    CHECK_EQ(s.px(32, 9), Screen::rgb(0x12));   // behind-sprite over backdrop is visible
  }
  {
    Screen s;
    s.vram(0x2022, {2});
    s.oam({8, 6, 0x20, 16});  // behind the background
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(16, 9), Screen::rgb(0x30));   // opaque BG hides it
    CHECK_EQ(s.px(23, 15), Screen::rgb(0x30));
    CHECK_EQ(s.px(16, 16), Screen::rgb(0x12));  // below the BG tile it is visible
  }
  {
    Screen s;  // overlapping sprites: the lower OAM index wins where both are opaque
    s.oam({20, 6, 0x00, 40,    // OAM 0: solid colour 1, palette 0  -> $12
           20, 7, 0x01, 44});  // OAM 1: solid colour 2, palette 1  -> $24
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(40, 21), Screen::rgb(0x12));
    CHECK_EQ(s.px(45, 21), Screen::rgb(0x12));  // overlap: sprite 0 on top
    CHECK_EQ(s.px(48, 21), Screen::rgb(0x24));  // only sprite 1 here
  }
  {
    Screen s;  // sprite left-edge clipping is separate from the background's
    s.oam({20, 6, 0x00, 4});
    s.scroll(0, 0);
    s.mask(0x18);  // both layers on, left 8 pixels hidden for both
    s.render();
    CHECK_EQ(s.px(4, 21), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(7, 21), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(8, 21), Screen::rgb(0x12));
  }

  // --- the 8-sprites-per-line limit and the overflow flag ---
  for (int count = 8; count <= 9; ++count) {
    Screen s;
    std::vector<u8> sprites;
    for (int i = 0; i < count; ++i) sprites.insert(sprites.end(), {50, 6, 0x00, static_cast<u8>(i * 8)});
    s.oam(sprites);
    s.scroll(0, 0);
    s.mask(kBoth);
    s.tick_until(1, 100);
    CHECK_EQ(s.px(0, 52), Screen::rgb(0x12));
    CHECK_EQ(s.px(63, 52), Screen::rgb(0x12));  // 8th sprite drawn
    CHECK_EQ(s.px(64, 52), Screen::rgb(kBackdrop));  // with 9 sprites, the 9th (X=64) is dropped
    const u8 status = s.ppu.read_reg(2);
    CHECK_EQ((status >> 5) & 1, count == 9 ? 1 : 0);  // overflow only with a 9th sprite
  }
  {
    Screen s;  // the 9th sprite really is dropped: put a distinguishable one there
    std::vector<u8> sprites;
    for (int i = 0; i < 8; ++i) sprites.insert(sprites.end(), {50, 6, 0x00, static_cast<u8>(i * 8)});
    sprites.insert(sprites.end(), {50, 7, 0x00, 100});  // 9th: would be colour 2 ($22)
    s.oam(sprites);
    s.scroll(0, 0);
    s.mask(kBoth);
    s.render();
    CHECK_EQ(s.px(100, 52), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(60, 52), Screen::rgb(0x12));
  }

  {
    // The "no sprite limit" option: the 9th and 10th are drawn, behind the
    // first 8, while the overflow flag and sprite 0 hit behave as on hardware.
    Screen s;
    s.ppu.set_sprite_limit(false);
    std::vector<u8> sprites;
    for (int i = 0; i < 8; ++i) sprites.insert(sprites.end(), {50, 6, 0x00, static_cast<u8>(i * 8)});
    sprites.insert(sprites.end(), {50, 7, 0x00, 100});      // 9th: colour 2 ($22)
    sprites.insert(sprites.end(), {50, 7, 0x01, 4});        // 10th, under the 1st: palette 1 colour 2 ($24)
    sprites.insert(sprites.end(), {50, 7, 0x41, 120});      // 11th, flipped (solid: same picture)
    s.oam(sprites);
    s.scroll(0, 0);
    s.mask(kBoth);
    s.tick_until(1, 100);
    CHECK_EQ(s.px(100, 52), Screen::rgb(0x22));  // drawn now
    CHECK_EQ(s.px(107, 52), Screen::rgb(0x22));
    CHECK_EQ(s.px(108, 52), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(4, 52), Screen::rgb(0x12));    // the 1st sprite stays in front of the 10th
    CHECK_EQ(s.px(120, 52), Screen::rgb(0x24));
    CHECK_EQ(s.px(100, 49), Screen::rgb(kBackdrop));  // only on the sprites' lines
    CHECK_EQ(s.px(100, 59), Screen::rgb(kBackdrop));
    CHECK_EQ((s.ppu.read_reg(2) >> 5) & 1, 1);   // the overflow flag is unchanged
    s.ppu.set_sprite_limit(true);  // and back: dropped again from the next frame
    s.tick_until(2, 100);
    CHECK_EQ(s.px(100, 52), Screen::rgb(kBackdrop));
  }

  // --- 8x16 sprites ---
  {
    Screen s;
    s.oam({9, 4, 0x00, 20});  // tile 4 -> pattern table 0, tiles 4 (top) and 5 (bottom)
    s.scroll(0, 0);
    s.mask(kBoth);
    s.ppu.write_reg(0, 0x20);  // 8x16
    s.render();
    CHECK_EQ(s.px(20, 10), Screen::rgb(0x12));  // tile 4 row 0
    CHECK_EQ(s.px(27, 17), Screen::rgb(0x32));  // tile 4 row 7, last pixel
    CHECK_EQ(s.px(20, 18), Screen::rgb(0x32));  // tile 5 row 0: the "3" in its corner
    CHECK_EQ(s.px(20, 25), Screen::rgb(kBackdrop));
  }
  {
    Screen s;
    s.oam({9, 4, 0x80, 20});  // 8x16, vertical flip: the two tiles swap places and each flips
    s.scroll(0, 0);
    s.mask(kBoth);
    s.ppu.write_reg(0, 0x20);
    s.render();
    CHECK_EQ(s.px(20, 25), Screen::rgb(0x12));  // tile 4's top row ends up on the last line
    CHECK_EQ(s.px(22, 25), Screen::rgb(0x32));
    // Line L of the sprite shows source row 15-L: L=7 is tile 5 row 0, L=8 is tile 4 row 7.
    CHECK_EQ(s.px(20, 17), Screen::rgb(0x32));  // tile 5's corner pixel
    CHECK_EQ(s.px(27, 17), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(27, 18), Screen::rgb(0x32));  // tile 4's bottom-right pixel
  }
  {
    Screen s;
    s.oam({9, 5, 0x00, 20});  // odd tile index selects pattern table 1 ($1000): empty
    s.scroll(0, 0);
    s.mask(kBoth);
    s.ppu.write_reg(0, 0x20);
    s.render();
    CHECK_EQ(s.px(20, 10), Screen::rgb(kBackdrop));
    CHECK_EQ(s.px(20, 18), Screen::rgb(kBackdrop));
  }

  // --- sprite 0 hit: which sprite counts, and exactly when it fires ---
  {
    Screen s;
    s.vram(0x2022, {2});  // opaque BG at x 16..23, y 8..15
    s.oam({200, 6, 0x00, 200,   // OAM 0: far away, never touches the BG
           8, 6, 0x00, 16});    // OAM 1: overlaps the BG, but is not sprite 0
    s.scroll(0, 0);
    s.mask(kBoth);
    s.tick_until(1, 100);
    CHECK_EQ((s.ppu.read_reg(2) >> 6) & 1, 0);
  }
  {
    Screen s;
    s.vram(0x2022, {2});
    s.oam({8, 6, 0x00, 16});  // OAM 0 overlaps: hit at its first pixel, line 9, x = 16
    s.scroll(0, 0);
    s.mask(kBoth);
    s.tick_until(1, 0);
    CHECK_EQ((s.ppu.read_reg(2) >> 6) & 1, 0);
    int hit_line = -1, hit_dot = -1;
    while (s.ppu.scanline() < 30) {
      s.ppu.tick();
      if ((s.ppu.read_reg(2) >> 6) & 1) {
        hit_line = s.ppu.scanline();
        hit_dot = s.ppu.dot();
        break;
      }
    }
    CHECK_EQ(hit_line, 9);
    CHECK_EQ(hit_dot, 18);  // pixel x=16 is produced at dot 17; the beam then stands at 18
  }

  // --- the picture is part of the machine's deterministic behaviour: save state mid-frame ---
  {
    Screen a;
    a.vram(0x2000, {1, 1, 2, 3});
    a.oam({20, 4, 0x42, 60, 40, 6, 0x21, 120});
    a.scroll(5, 3);
    a.mask(kBoth);
    a.tick_until(1, 100, 150);
    std::vector<u8> state;
    {
      Archive ar(state, Archive::Mode::Save);
      a.ppu.serialize(ar);
    }
    Screen b;
    Archive ar(state, Archive::Mode::Load);
    b.ppu.serialize(ar);
    CHECK(ar.ok());
    CHECK_EQ(ar.remaining(), 0);
    a.tick_until(2, 241);
    b.tick_until(2, 241);
    bool same = true;
    for (int i = 0; i < 256 * 240; ++i) same &= a.ppu.framebuffer()[i] == b.ppu.framebuffer()[i];
    CHECK(same);
  }
  return test_exit_code("ppu_render_test");
}
