// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SNES picture: backgrounds (Modes 0-7, offset-per-tile, mosaic, hires),
// sprites (32 per line, 34 slivers), windows, colour math, brightness.
// References: anomie's register and sprite documents, fullsnes, and bsnes'
// PPU for the corner cases (written from those descriptions; no code shared).

#include <algorithm>

#include "snes/core/cpu.h"
#include "snes/core/ppu.h"

namespace emu::snes {

namespace {

// Colour depth of BG1-4 in each mode (0: no such layer). Mode 7 is apart.
constexpr int kBpp[8][4] = {{2, 2, 2, 2}, {4, 4, 2, 0}, {4, 4, 0, 0}, {8, 4, 0, 0},
                            {8, 2, 0, 0}, {4, 2, 0, 0}, {4, 0, 0, 0}, {8, 0, 0, 0}};

// Depth of each layer and priority bit, per mode: the higher one is in front.
// [mode][layer][priority]; layers 0-3 are BG1-4 (two priorities), 4 is OBJ
// (four). Index 8: Mode 1 with BGMODE bit 3 (BG3's high tiles on top of all).
//   Mode 0:   S3 1H 2H S2 1L 2L S1 3H 4H S0 3L 4L   (front to back)
//   Mode 1:   S3 1H 2H S2 1L 2L S1 3H S0 3L
//   Mode 1+:  3H S3 1H 2H S2 1L 2L S1 S0 3L
//   Mode 2-6: S3 1H S2 2H S1 1L S0 2L
//   Mode 7:   S3 S2 2H S1 1 S0 2L   (2: EXTBG, the pixel's bit 7 is its priority)
struct Depths {
  u8 bg[4][2];
  u8 obj[4];
};
constexpr Depths kDepth[9] = {
    {{{8, 11}, {7, 10}, {2, 5}, {1, 4}}, {3, 6, 9, 12}},  // 0
    {{{6, 9}, {5, 8}, {1, 3}, {0, 0}}, {2, 4, 7, 10}},    // 1
    {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 8}},     // 2
    {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 8}},     // 3
    {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 8}},     // 4
    {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 8}},     // 5
    {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 8}},     // 6
    {{{3, 3}, {1, 5}, {0, 0}, {0, 0}}, {2, 4, 6, 7}},     // 7
    {{{5, 8}, {4, 7}, {1, 10}, {0, 0}}, {2, 3, 6, 9}},    // 1 with BG3 on top
};

// Sprite sizes by OBSEL bits 5-7: {small w, h, large w, h}.
constexpr int kObjSize[8][4] = {{8, 8, 16, 16},   {8, 8, 32, 32},   {8, 8, 64, 64},   {16, 16, 32, 32},
                                {16, 16, 64, 64}, {32, 32, 64, 64}, {16, 32, 32, 64}, {16, 32, 32, 32}};

// 5-bit channel x brightness (0-15) -> 8-bit.
struct Brightness {
  u8 v[16][32];
  constexpr Brightness() : v{} {
    for (int b = 0; b < 16; ++b)
      for (int c = 0; c < 32; ++c) v[b][c] = static_cast<u8>(((c << 3) | (c >> 2)) * (b + 1) / 16);
  }
};
constexpr Brightness kBright;

// Direct colour (8-bpp layers with CGWSEL bit 0): BBGGGRRR plus the tile's
// palette bits as the low bit of each channel.
u16 direct_color(int idx, int pal) {
  const int r = ((idx & 7) << 2) | ((pal & 1) << 1);
  const int g = (((idx >> 3) & 7) << 2) | (pal & 2);
  const int b = (((idx >> 6) & 3) << 3) | (pal & 4);
  return static_cast<u16>(r | g << 5 | b << 10);
}

u16 blend(u16 a, u16 b, bool subtract, bool half) {
  u16 out = 0;
  for (int shift = 0; shift < 15; shift += 5) {
    int ca = (a >> shift) & 31, cb = (b >> shift) & 31, c;
    if (subtract) {
      c = std::max(ca - cb, 0);
      if (half) c >>= 1;
    } else {
      c = ca + cb;
      if (half) c >>= 1;
      c = std::min(c, 31);
    }
    out = static_cast<u16>(out | c << shift);
  }
  return out;
}

u32 to_rgb(u16 c, int brightness) {
  const auto& t = kBright.v[brightness];
  return u32(t[c & 31]) << 16 | u32(t[(c >> 5) & 31]) << 8 | t[(c >> 10) & 31];
}

int sext13(int v) { return (v & 0x1000) ? (v | ~0x1FFF) : (v & 0x1FFF); }
int clip10(int v) { return (v & 0x2000) ? (v | ~1023) : (v & 1023); }  // Mode 7's scroll - centre

}  // namespace

// The beam as a pixel of the line: dots 18-273 draw pixels 0-255 (H in
// master clocks: 4 a dot). Later in the line (hblank, where HDMA writes)
// the line is done.
int Ppu::beam_x() const { return std::clamp((cpu_->hcounter() - 72) >> 2, 0, 256); }

bool Ppu::drawing_cgram() const {
  if (!cpu_ || forced_blank()) return false;
  const int v = cpu_->vcounter(), h = cpu_->hcounter();
  return v >= 1 && v < vdisp() && h >= 88 && h < 1096;
}

bool Ppu::drawing_oam() const { return cpu_ && !forced_blank() && cpu_->vcounter() < vdisp(); }

// What the sprite logic reads at the beam: during the line's first 256 dots,
// range evaluation (a sprite every 2 dots, from the first); then the tile
// fetch, through the high table.
u16 Ppu::oam_beam_address() const {
  const int dot = cpu_->hcounter() >> 2;
  const int first = (oam_reload_ & 0x8000) ? (oam_addr_ >> 2) & 0x7F : 0;
  if (dot < 256) return static_cast<u16>(((first + dot / 2) & 127) * 4);
  return static_cast<u16>(0x200 | (((dot - 256) / 2) & 0x1F));
}

void Ppu::catch_up() {
  if (!cpu_) return;
  const int v = cpu_->vcounter();
  if (v < 1 || v > (frame_overscan_ ? 239 : 224)) return;
  if (line_ != v) begin_line(v);
  const int x = beam_x();
  if (x > line_x_) {
    draw(line_x_, x);
    line_x_ = x;
  }
}

void Ppu::end_line(int v) {
  const int last = frame_overscan_ ? 239 : 224;
  if (v >= 1 && v <= last) {
    if (line_ != v) begin_line(v);
    if (line_x_ < 256) draw(line_x_, 256);
    line_ = -1;
    if (v == last) finish_frame();
  }
  if (v + 1 >= cpu_->lines_per_frame()) {  // a new frame starts: what it keeps for itself
    frame_interlace_ = interlace();
    frame_overscan_ = overscan();
    frame_hires_ = false;
    time_over_ = range_over_ = false;  // (cleared as vblank ends)
  }
}

void Ppu::finish_frame() {
  out_lines_ = frame_overscan_ ? 239 : 224;
  out_height_ = out_lines_ * (frame_interlace_ ? 2 : 1);
  if (frame_hires_) {
    out_ = fb_.data();
    out_width_ = 512;
  } else {  // (every line was 256 wide, drawn doubled)
    for (int y = 0; y < out_height_; ++y) {
      const u32* src = &fb_[static_cast<size_t>(y) * 512];
      u32* dst = &out256_[static_cast<size_t>(y) * 256];
      for (int x = 0; x < 256; ++x) dst[x] = src[2 * x];
    }
    out_ = out256_.data();
    out_width_ = 256;
  }
  ++frames_drawn_;
}

void Ppu::begin_line(int v) {
  line_ = v;
  line_x_ = 0;
  const int mode = regs_[0x05] & 7;
  line_bg_hires_ = mode == 5 || mode == 6;
  line_hires_ = line_bg_hires_ || (setini_ & 0x08);
  frame_hires_ |= line_hires_;
  // Vertical mosaic: blocks of `size` lines from the first visible line.
  const int size = (regs_[0x06] >> 4) + 1;
  if (v == 1 || --mosaic_count_ <= 0) {
    mosaic_count_ = size;
    mosaic_y_ = v;
  }
  eval_sprites(v);
}

void Ppu::draw(int x0, int x1) {
  const size_t row = static_cast<size_t>(frame_interlace_ ? (line_ - 1) * 2 + (cpu_->field() ? 1 : 0) : line_ - 1);
  u32* out = &fb_[row * 512];
  if (forced_blank()) {
    std::fill(out + 2 * x0, out + 2 * x1, 0u);
    return;
  }
  const u8 used = regs_[0x2C] | regs_[0x2D];
  for (int bg = 0; bg < 4; ++bg)
    if (used & (1 << bg)) draw_bg(bg, x0, x1);
  compose(x0, x1);
}

void Ppu::draw_bg(int bg, int x0, int x1) {
  const int mode = regs_[0x05] & 7;
  if (mode == 7) {
    if (bg == 0 || (bg == 1 && (setini_ & 0x40))) draw_mode7(bg, x0, x1);
    return;
  }
  const int bpp = kBpp[mode][bg];
  if (!bpp) return;
  const bool hires = mode == 5 || mode == 6;
  const u8 sc = regs_[0x07 + bg];
  const u16 map_base = static_cast<u16>((sc & 0xFC) << 8);
  const bool wide = sc & 1, tall = sc & 2;
  const u16 char_base = static_cast<u16>(((regs_[0x0B + (bg >> 1)] >> ((bg & 1) * 4)) & 0x0F) << 12);
  const bool big = regs_[0x05] & (0x10 << bg);
  const int tile_w = (big || hires) ? 16 : 8, tile_h = big ? 16 : 8;
  const int map_w = (wide ? 64 : 32) * tile_w, map_h = (tall ? 64 : 32) * tile_h;  // pixels (powers of 2)
  const int mosaic = (regs_[0x06] & (1 << bg)) ? (regs_[0x06] >> 4) + 1 : 1;
  int y = mosaic > 1 ? mosaic_y_ : line_;
  if (hires && frame_interlace_) y = y * 2 + (cpu_->field() ? 1 : 0);
  const bool opt = mode == 2 || mode == 4 || mode == 6;
  const int pal_base = mode == 0 ? bg * 32 : 0;
  const int pal_shift = bpp == 2 ? 2 : 4;
  const bool direct = bpp == 8 && (regs_[0x30] & 1);
  const u8* depth = kDepth[mode == 1 && (regs_[0x05] & 0x08) ? 8 : mode].bg[bg];
  const u16 hofs = bg_hofs_[bg], vofs = bg_vofs_[bg];
  auto& color = ln_.bg_color[bg];
  auto& z = ln_.bg_z[bg];

  // BG3's map entry at pixel (x, y) (offset-per-tile reads it): 8x8 tiles.
  auto bg3_entry = [&](int x, int yy) -> u16 {
    const u8 sc3 = regs_[0x09];
    const int tx = (x >> 3) & ((sc3 & 1) ? 63 : 31), ty = (yy >> 3) & ((sc3 & 2) ? 63 : 31);
    const u16 a = static_cast<u16>(((sc3 & 0xFC) << 8) + ((ty & 31) << 5) + (tx & 31) + ((tx & 32) ? 0x400 : 0) +
                                   ((ty & 32) ? ((sc3 & 1) ? 0x800 : 0x400) : 0));
    return vram_[a & 0x7FFF];
  };

  // One sliver (8 pixels of a tile row) decoded at a time.
  u32 cached_addr = ~0u;
  u8 sliver[8] = {};
  const int subs = hires ? 2 : 1;
  for (int x = x0; x < x1; ++x) {
    const int mx = x - x % mosaic;
    for (int s = 0; s < subs; ++s) {
      const int sx = hires ? mx * 2 + s : mx;  // in the layer's own resolution
      int h = hofs, v = vofs;
      if (opt) {  // offset-per-tile: each column after the first may take BG3's values
        const int fine = hires ? (h * 2) & 15 : h & 7;
        const int col = hires ? (sx + fine) >> 4 : (sx + fine) >> 3;
        if (col > 0) {
          const int ex = ((col - 1) << 3) + (bg_hofs_[2] & ~7);
          u16 he = bg3_entry(ex, bg_vofs_[2]);
          u16 ve = (mode == 4) ? 0 : bg3_entry(ex, bg_vofs_[2] + 8);
          if (mode == 4) {  // one entry: bit 15 says which
            if (he & 0x8000) ve = he, he = 0;
          }
          const u16 valid = bg == 0 ? 0x2000 : 0x4000;
          if (he & valid) h = (he & 0x3F8) | (hofs & 7);
          if (ve & valid) v = ve & 0x3FF;
        }
      }
      const int px = (sx + (hires ? h * 2 : h)) & (map_w - 1);
      const int py = (y + v) & (map_h - 1);
      const int tx = px / tile_w, ty = py / tile_h;
      const u16 map_addr = static_cast<u16>(map_base + ((ty & 31) << 5) + (tx & 31) + ((tx & 32) ? 0x400 : 0) +
                                            ((ty & 32) ? (wide ? 0x800 : 0x400) : 0));
      const u16 entry = vram_[map_addr & 0x7FFF];
      int ix = px & (tile_w - 1), iy = py & (tile_h - 1);
      if (entry & 0x4000) ix = tile_w - 1 - ix;
      if (entry & 0x8000) iy = tile_h - 1 - iy;
      const int tile = ((entry & 0x3FF) + (ix >> 3) + ((iy >> 3) << 4)) & 0x3FF;
      const u32 addr = (char_base + tile * (bpp * 4) + (iy & 7)) & 0x7FFF;
      if (addr != cached_addr) {
        cached_addr = addr;
        u16 planes[4] = {};
        for (int p = 0; p < bpp / 2; ++p) planes[p] = vram_[(addr + p * 8) & 0x7FFF];
        for (int b = 0; b < 8; ++b) {
          int idx = 0;
          for (int p = 0; p < bpp / 2; ++p)
            idx |= (((planes[p] >> (7 - b)) & 1) | ((planes[p] >> (15 - b)) & 1) << 1) << (2 * p);
          sliver[b] = static_cast<u8>(idx);
        }
      }
      const int idx = sliver[ix & 7];
      const int out = hires ? x * 2 + s : x;
      if (!idx) {
        z[out] = 0;
        continue;
      }
      const int pal = (entry >> 10) & 7;
      const u8 cg = static_cast<u8>((pal_base + (bpp == 8 ? 0 : pal << pal_shift) + idx) & 0xFF);
      color[out] = direct ? direct_color(idx, pal) : cgram_[cg];
      ln_.bg_cg[bg][out] = direct ? 0 : cg;
      z[out] = depth[(entry >> 13) & 1];
    }
  }
}

void Ppu::draw_mode7(int bg, int x0, int x1) {
  const u8 sel = regs_[0x1A];
  const int repeat = sel >> 6;
  const int a = m7_[0], b = m7_[1], c = m7_[2], d = m7_[3];
  const int cx = sext13(m7_[4]), cy = sext13(m7_[5]);
  const int ho = sext13(m7_hofs_), vo = sext13(m7_vofs_);
  int y = (regs_[0x06] & 1) ? mosaic_y_ : line_;  // (BG1's vertical mosaic serves both layers)
  if (sel & 0x02) y = 255 - y;
  const int sx0 = ((a * clip10(ho - cx)) & ~63) + ((b * clip10(vo - cy)) & ~63) + ((b * y) & ~63) + (cx << 8);
  const int sy0 = ((c * clip10(ho - cx)) & ~63) + ((d * clip10(vo - cy)) & ~63) + ((d * y) & ~63) + (cy << 8);
  const int mosaic = (regs_[0x06] & (1 << bg)) ? (regs_[0x06] >> 4) + 1 : 1;
  const bool direct = bg == 0 && (regs_[0x30] & 1);
  const u8* depth = kDepth[7].bg[bg];
  auto& color = ln_.bg_color[bg];
  auto& z = ln_.bg_z[bg];
  for (int x = x0; x < x1; ++x) {
    int xx = x - x % mosaic;
    if (sel & 0x01) xx = 255 - xx;
    const int px = (sx0 + a * xx) >> 8, py = (sy0 + c * xx) >> 8;
    const bool outside = (px | py) & ~1023;
    int pixel;
    if (outside && repeat == 2) {
      pixel = 0;  // transparent outside the 1024x1024 map
    } else {
      const int tile = (outside && repeat == 3) ? 0 : vram_[((py & 1023) >> 3) * 128 + ((px & 1023) >> 3)] & 0xFF;
      pixel = vram_[(tile << 6) + ((py & 7) << 3) + (px & 7)] >> 8;
    }
    int prio = 0;
    if (bg == 1) {  // EXTBG: 7 bits of colour, bit 7 the priority
      prio = pixel >> 7;
      pixel &= 0x7F;
    }
    if (!pixel) {
      z[x] = 0;
      continue;
    }
    color[x] = direct ? direct_color(pixel, 0) : cgram_[pixel];
    ln_.bg_cg[bg][x] = direct ? 0 : static_cast<u8>(pixel);
    z[x] = depth[prio];
  }
}

// The sprites of line v, as the PPU finds them during line v-1: up to 32 in
// range (OAM order from the first, which OAMADD's priority bit can rotate),
// then up to 34 slivers of 8 pixels, fetched in reverse order (so when time
// runs out, the first sprites are the ones lost). Where they overlap, the
// first in OAM order is on top, whatever the priorities.
void Ppu::eval_sprites(int v) {
  ln_.obj_index.fill(0);
  // The evaluation runs during the line before (from about dot 22); with the
  // display still off then (turned on later in that line, or during this
  // one), this line has no sprites.
  if (forced_blank() || display_on_line_ == v || (display_on_line_ == v - 1 && display_on_h_ >= 88)) return;
  const u8 obsel = regs_[0x01];
  const int* size = kObjSize[obsel >> 5];
  const u16 base = static_cast<u16>((obsel & 7) << 13);
  const u16 gap = static_cast<u16>((((obsel >> 3) & 3) + 1) << 12);
  const bool obj_interlace = frame_interlace_ && (setini_ & 0x02);
  const int el = v - 1;  // the line the evaluation runs on
  const int first = (oam_reload_ & 0x8000) ? (oam_addr_ >> 2) & 0x7F : 0;

  int list[32], count = 0;
  for (int i = 0; i < 128; ++i) {
    const int n = (first + i) & 127;
    const u8 high = static_cast<u8>(oam_[512 + (n >> 2)] >> ((n & 3) * 2));
    const int x = oam_[n * 4] | (high & 1) << 8;
    const int y = oam_[n * 4 + 1];
    const int w = size[(high & 2) ? 2 : 0], h = size[(high & 2) ? 3 : 1];
    if (x > 256 && x + w - 1 < 512) continue;  // entirely off the right (X 257-511, not wrapping)
    const int hh = obj_interlace ? h >> 1 : h;
    if (!((el >= y && el < y + hh) || (y + hh >= 256 && el < ((y + hh) & 255)))) continue;
    if (count == 32) {
      range_over_ = true;
      break;
    }
    list[count++] = n;
  }

  int slivers = 0;
  for (int i = count - 1; i >= 0 && slivers <= 34; --i) {
    const int n = list[i];
    const u8 high = static_cast<u8>(oam_[512 + (n >> 2)] >> ((n & 3) * 2));
    const int x = oam_[n * 4] | (high & 1) << 8;
    const int y = oam_[n * 4 + 1];
    const u8 chr = oam_[n * 4 + 2], attr = oam_[n * 4 + 3];
    const int w = size[(high & 2) ? 2 : 0], h = size[(high & 2) ? 3 : 1];
    int row = (el - y) & 0xFF;
    if (obj_interlace) row = row * 2 + (cpu_->field() ? 1 : 0);
    if (attr & 0x80) {  // vertical flip (rectangular sprites flip each square half)
      if (w == h) row = h - 1 - row;
      else if (row < w) row = w - 1 - row;
      else row = w + (w - 1 - (row - w));
    }
    const int chrx = chr & 15, chry = ((chr >> 4) + (row >> 3)) & 15;
    const u16 names = static_cast<u16>(base + ((attr & 1) ? gap : 0));
    const int pal = 128 + ((attr >> 1) & 7) * 16;
    const u8 prio = (attr >> 4) & 3;
    const bool hflip = attr & 0x40;
    const int tiles = w >> 3;
    for (int t = 0; t < tiles; ++t) {
      const int sx = (x + t * 8) & 511;
      if (x != 256 && sx >= 256 && sx + 7 < 512) continue;  // off screen: not fetched
      if (++slivers > 34) {
        time_over_ = true;
        break;
      }
      const int mx = hflip ? tiles - 1 - t : t;
      const u16 addr = static_cast<u16>((names + (((chry << 4) + ((chrx + mx) & 15)) << 4) + (row & 7)) & 0x7FFF);
      const u16 p01 = vram_[addr], p23 = vram_[(addr + 8) & 0x7FFF];
      for (int bit = 0; bit < 8; ++bit) {
        const int px = (sx + bit) & 511;
        if (px >= 256) continue;
        const int k = hflip ? bit : 7 - bit;
        const int idx = ((p01 >> k) & 1) | ((p01 >> (k + 8)) & 1) << 1 | ((p23 >> k) & 1) << 2 | ((p23 >> (k + 8)) & 1) << 3;
        if (!idx) continue;
        ln_.obj_index[static_cast<size_t>(px)] = static_cast<u8>(pal + idx);
        ln_.obj_prio[static_cast<size_t>(px)] = prio;
      }
    }
  }
}

void Ppu::compose(int x0, int x1) {
  const size_t row = static_cast<size_t>(frame_interlace_ ? (line_ - 1) * 2 + (cpu_->field() ? 1 : 0) : line_ - 1);
  u32* out = &fb_[row * 512];
  const int mode = regs_[0x05] & 7;
  const Depths& depth = kDepth[mode == 1 && (regs_[0x05] & 0x08) ? 8 : mode];
  u8 present = 0;  // the layers this mode has
  for (int bg = 0; bg < 4; ++bg)
    if (kBpp[mode][bg] && (mode != 7 || bg == 0 || (bg == 1 && (setini_ & 0x40)))) present |= u8(1 << bg);
  const u8 tm = regs_[0x2C] & (present | 0x10), ts = regs_[0x2D] & (present | 0x10);
  const u8 tmw = regs_[0x2E], tsw = regs_[0x2F];
  const u8 cgwsel = regs_[0x30], cgadsub = regs_[0x31];
  const int brightness = inidisp_ & 0x0F;
  const bool bg_hires = mode == 5 || mode == 6;
  const bool hires = bg_hires || (setini_ & 0x08);

  // Windows: 6 areas (BG1-4, OBJ, colour), each from window 1 and 2.
  const int w1l = regs_[0x26], w1r = regs_[0x27], w2l = regs_[0x28], w2r = regs_[0x29];
  u8 sel[6], logic[6];
  sel[0] = regs_[0x23] & 15, sel[1] = regs_[0x23] >> 4, sel[2] = regs_[0x24] & 15, sel[3] = regs_[0x24] >> 4;
  sel[4] = regs_[0x25] & 15, sel[5] = regs_[0x25] >> 4;
  for (int i = 0; i < 4; ++i) logic[i] = (regs_[0x2A] >> (2 * i)) & 3;
  logic[4] = regs_[0x2B] & 3, logic[5] = (regs_[0x2B] >> 2) & 3;
  auto window = [&](int i, bool in1, bool in2) -> bool {
    const u8 s = sel[i];
    const bool e1 = s & 2, e2 = s & 8;
    const bool a = in1 ^ bool(s & 1), b = in2 ^ bool(s & 4);
    if (!e1 && !e2) return false;
    if (!e2) return a;
    if (!e1) return b;
    switch (logic[i]) {
      case 0: return a || b;
      case 1: return a && b;
      case 2: return a != b;
      default: return a == b;
    }
  };

  for (int x = x0; x < x1; ++x) {
    const bool in1 = x >= w1l && x <= w1r, in2 = x >= w2l && x <= w2r;
    u8 masked = 0;  // window results, bit per area
    for (int i = 0; i < 6; ++i)
      if (window(i, in1, in2)) masked |= u8(1 << i);

    // The front layer of a screen: its colour, which layer (0-3 BG, 4 OBJ, 5 backdrop), OBJ palette >= 4.
    struct Pick {
      u16 color;
      int layer;
      bool obj_math;
      bool any;
      u8 cg;
    };
    auto pick = [&](u8 on, u8 win, int sub) -> Pick {
      Pick p{cgram_[0], 5, false, false, 0};
      int best = 0;
      const u8 show = on & ~(win & masked);
      const int i = bg_hires ? x * 2 + sub : x;
      for (int bg = 0; bg < 4; ++bg) {
        if (!(show & (1 << bg))) continue;
        const int zz = ln_.bg_z[bg][static_cast<size_t>(i)];
        if (zz > best)
          best = zz, p = {ln_.bg_color[bg][static_cast<size_t>(i)], bg, false, true, ln_.bg_cg[bg][static_cast<size_t>(i)]};
      }
      const u8 oi = ln_.obj_index[static_cast<size_t>(x)];
      if ((show & 0x10) && oi) {
        const int zz = depth.obj[ln_.obj_prio[static_cast<size_t>(x)]];
        if (zz > best) p = {cgram_[oi], 4, oi >= 192, true, oi};
      }
      return p;
    };
    const Pick main = pick(tm, tmw, 1);
    const Pick sub = pick(ts, tsw, 0);
    cg_beam_ = main.cg;

    // Colour math, on the main screen.
    const bool cw = masked & 0x20;
    bool clip;
    switch (cgwsel >> 6) {
      case 0: clip = false; break;
      case 1: clip = !cw; break;
      case 2: clip = cw; break;
      default: clip = true; break;
    }
    bool allow;
    switch ((cgwsel >> 4) & 3) {
      case 0: allow = true; break;
      case 1: allow = cw; break;
      case 2: allow = !cw; break;
      default: allow = false; break;
    }
    const bool layer_math = main.layer == 4 ? main.obj_math && (cgadsub & 0x10) : (cgadsub >> main.layer) & 1;
    u16 c = clip ? 0 : main.color;
    if (allow && layer_math) {
      const bool use_sub = cgwsel & 0x02;
      const bool sub_pixel = use_sub && sub.any;
      const u16 other = sub_pixel ? sub.color : fixed_color_;
      // Half: not where the main screen is forced black, nor against the
      // sub screen's backdrop (the fixed colour stands in for it, unhalved).
      const bool half = (cgadsub & 0x40) && !clip && (sub_pixel || !use_sub);
      c = blend(c, other, cgadsub & 0x80, half);
    }
    const u32 main_rgb = to_rgb(c, brightness);
    out[2 * x + 1] = main_rgb;
    if (!hires) {
      out[2 * x] = main_rgb;
      continue;
    }
    // Hires: the even pixel is the sub screen's (its backdrop: CGRAM 0), with
    // the same colour math against the main screen's colour.
    u16 e = clip ? 0 : (sub.any ? sub.color : cgram_[0]);
    if (allow && layer_math) {
      const bool use_sub = cgwsel & 0x02;
      const bool blend_main = use_sub && sub.any;
      e = blend(e, blend_main ? main.color : fixed_color_, cgadsub & 0x80,
                (cgadsub & 0x40) && !clip && (blend_main || !use_sub));
    }
    out[2 * x] = to_rgb(e, brightness);
  }
}

}  // namespace emu::snes
