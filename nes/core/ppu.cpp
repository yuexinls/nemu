// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/ppu.h"
#include "nes/core/palette.h"

#include <algorithm>

namespace emu::nes {

void Ppu::power_on() {
  ctrl_ = mask_ = 0;
  vblank_ = sprite0_hit_ = sprite_overflow_ = false;
  overflow_dot_ = -1;
  v_ = t_ = 0;
  fine_x_ = 0;
  w_ = false;
  read_buffer_ = io_latch_ = oam_addr_ = 0;
  suppress_vbl_ = false;
  oam_.fill(0);
  nametable_.fill(0);
  // Palette RAM powers up with leftover values. These are the ones blargg read
  // from his console (power_up_palette test); any real NES has some such pattern.
  palette_ = {0x09, 0x01, 0x00, 0x01, 0x00, 0x02, 0x02, 0x0D, 0x08, 0x10, 0x08, 0x24, 0x00, 0x00, 0x04, 0x2C,
              0x09, 0x01, 0x34, 0x03, 0x00, 0x04, 0x00, 0x14, 0x08, 0x3A, 0x00, 0x02, 0x00, 0x20, 0x2C, 0x08};
  scanline_ = dot_ = 0;
  frame_ = 0;
  dot_clock_ = 0;
  last_2007_read_ = ~u64{0} - 64;
  latch_refresh_.fill(0);
  bg_pattern_lo_ = bg_pattern_hi_ = bg_attr_lo_ = bg_attr_hi_ = 0;
  nt_latch_ = at_latch_ = pt_lo_latch_ = pt_hi_latch_ = 0;
  secondary_oam_.fill(0xFF);
  sprite_count_ = 0;
  sprite0_next_ = sprite0_line_ = false;
  sprites_.fill(SpriteUnit{});
  std::fill(framebuffer_.begin(), framebuffer_.end(), 0u);
}

void Ppu::reset() {
  ctrl_ = mask_ = 0;
  w_ = false;
  read_buffer_ = 0;
  t_ = 0;
  fine_x_ = 0;
}

namespace {

constexpr u64 kLatchDecayDots = 3221591;  // 600 ms at 5.369318 MHz

u8 reverse_bits(u8 b) {
  b = static_cast<u8>((b & 0xF0) >> 4 | (b & 0x0F) << 4);
  b = static_cast<u8>((b & 0xCC) >> 2 | (b & 0x33) << 2);
  b = static_cast<u8>((b & 0xAA) >> 1 | (b & 0x55) << 1);
  return b;
}

}  // namespace

void Ppu::decay_latch() {
  for (int i = 0; i < 8; ++i)
    if ((io_latch_ >> i & 1) && dot_clock_ - latch_refresh_[i] > kLatchDecayDots)
      io_latch_ &= static_cast<u8>(~(1 << i));
}

void Ppu::refresh_latch(u8 value, u8 mask) {
  for (int i = 0; i < 8; ++i) {
    if (!(mask >> i & 1)) continue;
    if (value >> i & 1) {
      io_latch_ |= static_cast<u8>(1 << i);
      latch_refresh_[i] = dot_clock_;
    } else {
      io_latch_ &= static_cast<u8>(~(1 << i));
    }
  }
}

void Ppu::tick() {
  ++dot_clock_;
  if (scanline_ == 241 && dot_ == 1) {
    if (!suppress_vbl_) vblank_ = true;
    suppress_vbl_ = false;
  } else if (scanline_ == 261 && dot_ == 1) {
    vblank_ = sprite0_hit_ = sprite_overflow_ = false;
  }

  if (scanline_ < 240 || scanline_ == 261) {  // visible lines and the pre-render line
    if (rendering_enabled()) render_pipeline();
    if (scanline_ < 240 && dot_ >= 1 && dot_ <= 256) emit_pixel();
  }

  // On odd frames the pre-render line is one dot short while rendering is on.
  if (scanline_ == 261 && dot_ == 339 && (frame_ & 1) && rendering_enabled()) {
    scanline_ = dot_ = 0;
    ++frame_;
    return;
  }
  if (++dot_ == kDotsPerLine) {
    dot_ = 0;
    if (++scanline_ == kLines) {
      scanline_ = 0;
      ++frame_;
    }
  }
}

u32 Ppu::palette_rgb(u8 color, u8 emphasis) { return kNtscPalette[(color & 0x3F) | ((emphasis & 7) << 6)]; }

// ---- Rendering --------------------------------------------------------------

void Ppu::increment_x() {
  if ((v_ & 0x001F) == 31) {
    v_ = static_cast<u16>((v_ & ~0x001F) ^ 0x0400);  // wrap into the next nametable
  } else {
    ++v_;
  }
}

void Ppu::increment_y() {
  if ((v_ & 0x7000) != 0x7000) {
    v_ = static_cast<u16>(v_ + 0x1000);  // fine Y
    return;
  }
  v_ &= ~0x7000;
  unsigned y = (v_ & 0x03E0) >> 5;  // coarse Y
  if (y == 29) {
    y = 0;
    v_ ^= 0x0800;  // wrap into the other vertical nametable
  } else if (y == 31) {
    y = 0;         // out-of-range rows wrap without switching nametable
  } else {
    ++y;
  }
  v_ = static_cast<u16>((v_ & ~0x03E0) | (y << 5));
}

void Ppu::shift_background() {
  bg_pattern_lo_ = static_cast<u16>(bg_pattern_lo_ << 1);
  bg_pattern_hi_ = static_cast<u16>(bg_pattern_hi_ << 1);
  bg_attr_lo_ = static_cast<u16>(bg_attr_lo_ << 1);
  bg_attr_hi_ = static_cast<u16>(bg_attr_hi_ << 1);
}

void Ppu::load_background() {
  bg_pattern_lo_ = static_cast<u16>((bg_pattern_lo_ & 0xFF00) | pt_lo_latch_);
  bg_pattern_hi_ = static_cast<u16>((bg_pattern_hi_ & 0xFF00) | pt_hi_latch_);
  bg_attr_lo_ = static_cast<u16>((bg_attr_lo_ & 0xFF00) | ((at_latch_ & 1) ? 0xFF : 0x00));
  bg_attr_hi_ = static_cast<u16>((bg_attr_hi_ & 0xFF00) | ((at_latch_ & 2) ? 0xFF : 0x00));
}

// Sprite evaluation for the *next* line: copy up to 8 sprites whose Y range
// covers the current scanline into secondary OAM, and reproduce the hardware's
// buggy overflow check once 8 have been found. (Done in one step at dot 65;
// real hardware spreads it over dots 65-256, which only matters to code that
// reads or writes OAM mid-line.)
// Computed in one step at dot 65, but the overflow flag is raised at the dot
// the hardware's scan gets there: each OAM entry checked costs 2 dots (read on
// an odd dot, write on the even one), each in-range entry 6 more to copy the
// rest of it (blargg sprite_overflow 3.Timing).
void Ppu::evaluate_sprites() {
  const int height = (ctrl_ & 0x20) ? 16 : 8;
  secondary_oam_.fill(0xFF);
  sprite_count_ = 0;
  sprite0_next_ = false;
  overflow_dot_ = -1;
  int dot = 65;  // where the next check's read happens
  int n = 0;
  for (; n < 64 && sprite_count_ < 8; ++n) {
    const int diff = scanline_ - oam_[n * 4];
    dot += 2;
    if (diff < 0 || diff >= height) continue;
    dot += 6;
    if (n == 0) sprite0_next_ = true;
    for (int b = 0; b < 4; ++b) secondary_oam_[sprite_count_ * 4 + b] = oam_[n * 4 + b];
    ++sprite_count_;
  }
  extra_count_ = 0;
  if (!sprite_limit_) {  // (the option: every other sprite on the line, in OAM order)
    for (int k = n; k < 64; ++k) {
      const int d = scanline_ - oam_[k * 4];
      if (d < 0 || d >= height) continue;
      for (int b = 0; b < 4; ++b) extra_oam_[extra_count_ * 4 + b] = oam_[k * 4 + b];
      ++extra_count_;
    }
  }
  // Overflow: once the list is full the hardware keeps scanning, but advances
  // the byte offset along with the sprite index, so it compares the wrong
  // bytes (tile, attribute, X) as if they were Y coordinates.
  int m = 0;
  while (n < 64 && sprite_count_ == 8) {
    const int diff = scanline_ - oam_[n * 4 + m];
    if (diff >= 0 && diff < height) {
      overflow_dot_ = dot + kOverflowFlagDelay;
      break;
    }
    dot += 2;
    ++n;
    m = (m + 1) & 3;
  }
}

// Sprite pattern fetch, split over the two halves of a slot so that the PPU
// address bus changes at the dots where it does on hardware (it matters to
// boards that watch A12).
void Ppu::fetch_sprite_low(int slot) {
  const bool tall = (ctrl_ & 0x20) != 0;
  if (slot >= sprite_count_) {
    // Empty slot: the PPU still fetches (tile $FF) so the pattern-table
    // address lines toggle exactly as on hardware; the result is ignored.
    const u16 base = tall ? 0x1000 : ((ctrl_ & 0x08) ? 0x1000 : 0x0000);
    sprite_addr_ = static_cast<u16>(base + 0xFF * 16);
  } else {
    const u8 y = secondary_oam_[slot * 4 + 0];
    const u8 tile = secondary_oam_[slot * 4 + 1];
    const u8 attr = secondary_oam_[slot * 4 + 2];
    int row = scanline_ - y;
    if (attr & 0x80) row = (tall ? 15 : 7) - row;  // vertical flip
    if (tall) {
      sprite_addr_ = static_cast<u16>(((tile & 1) ? 0x1000 : 0x0000) + ((tile & 0xFE) + (row >= 8 ? 1 : 0)) * 16 + (row & 7));
    } else {
      sprite_addr_ = static_cast<u16>(((ctrl_ & 0x08) ? 0x1000 : 0x0000) + tile * 16 + row);
    }
  }
  sprite_lo_ = vram_read(sprite_addr_);
}

void Ppu::fetch_sprite_high(int slot) {
  u8 hi = vram_read(static_cast<u16>(sprite_addr_ + 8));
  SpriteUnit& s = sprites_[slot];
  if (slot >= sprite_count_) {
    s.active = false;
    return;
  }
  u8 lo = sprite_lo_;
  const u8 attr = secondary_oam_[slot * 4 + 2];
  if (attr & 0x40) {  // horizontal flip: the shifters always shift left
    lo = reverse_bits(lo);
    hi = reverse_bits(hi);
  }
  s.lo = lo;
  s.hi = hi;
  s.attr = attr;
  s.x = secondary_oam_[slot * 4 + 3];
  s.active = true;
}

void Ppu::fetch_extras() {
  extras_line_ = 0;
  if (sprite_limit_ || !mapper_) return;
  const bool tall = (ctrl_ & 0x20) != 0;
  for (int i = 0; i < extra_count_; ++i) {
    const u8 y = extra_oam_[i * 4 + 0], tile = extra_oam_[i * 4 + 1], attr = extra_oam_[i * 4 + 2];
    int row = scanline_ - y;
    if (attr & 0x80) row = (tall ? 15 : 7) - row;
    const u16 addr = tall ? static_cast<u16>(((tile & 1) ? 0x1000 : 0) + ((tile & 0xFE) + (row >= 8 ? 1 : 0)) * 16 + (row & 7))
                          : static_cast<u16>(((ctrl_ & 0x08) ? 0x1000 : 0) + tile * 16 + row);
    u8 lo = mapper_->ppu_peek(addr), hi = mapper_->ppu_peek(static_cast<u16>(addr + 8));
    if (attr & 0x40) lo = reverse_bits(lo), hi = reverse_bits(hi);
    extras_[static_cast<size_t>(i)] = {lo, hi, attr, extra_oam_[i * 4 + 3], true};
  }
  extras_line_ = extra_count_;
}

// One dot of fetching, shifting and scroll-register upkeep. Called on visible
// lines and the pre-render line while rendering is enabled.
void Ppu::render_pipeline() {
  const int c = dot_;

  if ((c >= 2 && c <= 257) || (c >= 322 && c <= 337)) shift_background();

  if ((c >= 1 && c <= 256) || (c >= 321 && c <= 336)) {
    switch ((c - 1) & 7) {
      case 0:
        load_background();
        nt_latch_ = vram_read(static_cast<u16>(0x2000 | (v_ & 0x0FFF)));
        break;
      case 2: {
        u8 at = vram_read(static_cast<u16>(0x23C0 | (v_ & 0x0C00) | ((v_ >> 4) & 0x38) | ((v_ >> 2) & 0x07)));
        if (v_ & 0x40) at >>= 4;  // bottom half of the 32x32 attribute block
        if (v_ & 0x02) at >>= 2;  // right half
        at_latch_ = at & 3;
        break;
      }
      case 4:
        pt_lo_latch_ = vram_read(static_cast<u16>(((ctrl_ & 0x10) ? 0x1000 : 0) + nt_latch_ * 16 + ((v_ >> 12) & 7)));
        break;
      case 6:
        pt_hi_latch_ = vram_read(static_cast<u16>(((ctrl_ & 0x10) ? 0x1000 : 0) + nt_latch_ * 16 + ((v_ >> 12) & 7) + 8));
        break;
      case 7:
        increment_x();
        break;
    }
  }

  if (c == 256) increment_y();
  if (c == 257) {
    load_background();
    v_ = static_cast<u16>((v_ & ~0x041F) | (t_ & 0x041F));  // horizontal bits t -> v
  }
  if (scanline_ == 261 && c >= 280 && c <= 304)
    v_ = static_cast<u16>((v_ & ~0x7BE0) | (t_ & 0x7BE0));  // vertical bits t -> v

  // Unused nametable fetches at the end of the line.
  if (c == 338 || c == 340) nt_latch_ = vram_read(static_cast<u16>(0x2000 | (v_ & 0x0FFF)));

  // Sprites
  if (c == 1) {
    secondary_oam_.fill(0xFF);  // dots 1-64 clear secondary OAM
  } else if (c == 65) {
    if (scanline_ < 240) evaluate_sprites();
    else sprite_count_ = 0, sprite0_next_ = false, overflow_dot_ = -1, extra_count_ = 0;
  }
  if (c == overflow_dot_) {
    sprite_overflow_ = true;
    overflow_dot_ = -1;  // once: it must not fire again on a later line
  }
  if (c == 257) sprite0_line_ = sprite0_next_;
  if (c == 320) fetch_extras();  // (after the hardware's own fetches, with the same banks)  // this line's pixels are done: hand over to the next
  if (c >= 257 && c <= 320) {  // eight 8-dot slots: two garbage nametable fetches, then the pattern bytes
    const int k = (c - 257) & 7;
    const int slot = (c - 257) >> 3;
    if (k == 0 || k == 2) vram_read(static_cast<u16>(0x2000 | (v_ & 0x0FFF)));
    else if (k == 4) fetch_sprite_low(slot);
    else if (k == 6) fetch_sprite_high(slot);
  }
}

void Ppu::emit_pixel() {
  const int x = dot_ - 1;
  const bool show_bg = (mask_ & 0x08) && (x >= 8 || (mask_ & 0x02));
  const bool show_sp = (mask_ & 0x10) && (x >= 8 || (mask_ & 0x04));

  u8 bg_px = 0, bg_pal = 0;
  if (show_bg) {
    const u16 bit = static_cast<u16>(0x8000 >> fine_x_);
    bg_px = static_cast<u8>(((bg_pattern_hi_ & bit) ? 2 : 0) | ((bg_pattern_lo_ & bit) ? 1 : 0));
    bg_pal = static_cast<u8>(((bg_attr_hi_ & bit) ? 2 : 0) | ((bg_attr_lo_ & bit) ? 1 : 0));
  }

  u8 sp_px = 0, sp_pal = 0;
  bool sp_behind = false, sp_is_zero = false;
  if (mask_ & 0x10) {  // units keep shifting even where output is clipped
    for (int i = 7; i >= 0; --i) {
      SpriteUnit& s = sprites_[i];
      if (!s.active || s.x != 0) continue;
      const u8 px = static_cast<u8>(((s.hi & 0x80) ? 2 : 0) | ((s.lo & 0x80) ? 1 : 0));
      if (px) {  // iterating from slot 7 down leaves the lowest slot as the winner
        sp_px = px;
        sp_pal = s.attr & 3;
        sp_behind = (s.attr & 0x20) != 0;
        sp_is_zero = (i == 0) && sprite0_line_;
      }
    }
  }
  if (!sp_px && extras_line_ && (mask_ & 0x10)) {  // (behind the 8: they come later in OAM)
    for (int i = 0; i < extras_line_; ++i) {
      const SpriteUnit& s = extras_[static_cast<size_t>(i)];
      const int dx = x - s.x;
      if (dx < 0 || dx > 7) continue;
      const u8 px = static_cast<u8>((((s.hi << dx) & 0x80) ? 2 : 0) | (((s.lo << dx) & 0x80) ? 1 : 0));
      if (px) {
        sp_px = px;
        sp_pal = s.attr & 3;
        sp_behind = (s.attr & 0x20) != 0;
        break;
      }
    }
  }
  if (!show_sp) sp_px = 0;

  // Sprite 0 hit: both opaque, never at x = 255.
  if (sp_is_zero && sp_px && bg_px && x != 255) sprite0_hit_ = true;

  u8 index;  // palette RAM index
  if (!bg_px && !sp_px) {
    index = 0;
    // With rendering off the backdrop is whatever v points at inside palette RAM.
    if (!rendering_enabled() && (v_ & 0x3F00) == 0x3F00) index = static_cast<u8>(v_ & 0x1F);
  } else if (!bg_px) {
    index = static_cast<u8>(0x10 | (sp_pal << 2) | sp_px);
  } else if (!sp_px) {
    index = static_cast<u8>((bg_pal << 2) | bg_px);
  } else {
    index = sp_behind ? static_cast<u8>((bg_pal << 2) | bg_px) : static_cast<u8>(0x10 | (sp_pal << 2) | sp_px);
  }
  u8 color = palette_[palette_index(index)];
  if (mask_ & 0x01) color &= 0x30;  // greyscale
  framebuffer_[scanline_ * kWidth + x] = kNtscPalette[(color & 0x3F) | ((mask_ & 0xE0) << 1)];  // + emphasis bits

  // Advance the sprite units after composing this pixel.
  if (mask_ & 0x10) {
    for (SpriteUnit& s : sprites_) {
      if (!s.active) continue;
      if (s.x > 0) {
        --s.x;
      } else {
        s.lo = static_cast<u8>(s.lo << 1);
        s.hi = static_cast<u8>(s.hi << 1);
      }
    }
  }
}

// ---- VRAM address space ----------------------------------------------------

u16 Ppu::nametable_index(u16 addr) const {
  const unsigned a = (addr - 0x2000u) & 0x0FFF;
  const unsigned table = a >> 10;  // 0..3
  const unsigned offset = a & 0x3FF;
  const unsigned page = mapper_ ? mapper_->nametable_page(table) : (table >> 1);
  return static_cast<u16>(((page & 3) << 10) | offset);
}

unsigned Ppu::palette_index(u16 addr) {
  unsigned i = addr & 0x1F;
  if ((i & 0x13) == 0x10) i &= ~0x10u;  // $3F10/14/18/1C mirror $3F00/04/08/0C
  return i;
}

u8 Ppu::vram_read(u16 addr) {
  addr &= 0x3FFF;
  if (addr < 0x3F00 && mapper_ && mapper_->wants_ppu_address()) mapper_->ppu_address(addr, dot_clock_);
  if (addr < 0x2000) return mapper_ ? mapper_->ppu_read(addr) : 0;
  if (addr < 0x3F00) return nametable_[nametable_index(addr)];
  return palette_[palette_index(addr)];
}

void Ppu::vram_write(u16 addr, u8 value) {
  addr &= 0x3FFF;
  if (addr < 0x3F00 && mapper_ && mapper_->wants_ppu_address()) mapper_->ppu_address(addr, dot_clock_);
  if (addr < 0x2000) {
    if (mapper_) mapper_->ppu_write(addr, value);
  } else if (addr < 0x3F00) {
    nametable_[nametable_index(addr)] = value;
  } else {
    palette_[palette_index(addr)] = value & 0x3F;
  }
}

// ---- CPU-visible registers ($2000-$2007) -----------------------------------

u8 Ppu::read_reg(unsigned reg) {
  decay_latch();
  switch (reg & 7) {
    case 2: {  // PPUSTATUS: bits 7-5 come from the PPU, 4-0 from the decay latch
      const u8 value = static_cast<u8>((vblank_ ? 0x80 : 0) | (sprite0_hit_ ? 0x40 : 0) |
                                       (sprite_overflow_ ? 0x20 : 0) | (io_latch_ & 0x1F));
      // Reading one dot before the flag would be set reads it as clear and
      // keeps it from being set at all this frame.
      if (scanline_ == 241 && dot_ == 1) suppress_vbl_ = true;
      vblank_ = false;
      w_ = false;
      refresh_latch(value, 0xE0);
      return value;
    }
    case 4: {  // OAMDATA: every bit is driven by the PPU
      u8 value = oam_[oam_addr_];
      if ((oam_addr_ & 3) == 2) value &= 0xE3;  // attribute bits 2-4 do not exist
      refresh_latch(value, 0xFF);
      return value;
    }
    case 7: {  // PPUDATA: reads below the palette are delayed by one read
      // Two reads on consecutive CPU cycles (LDA $20F7,X crossing a page) are
      // too fast for the PPU: the second is lost and the CPU sees the bus as the
      // first left it. On hardware the outcome depends on the CPU/PPU alignment;
      // this is one of the documented ones (blargg double_2007_read).
      if (dot_clock_ - last_2007_read_ < kPpuDataRecoveryDots) return io_latch_;
      last_2007_read_ = dot_clock_;
      const u16 addr = v_ & 0x3FFF;
      u8 value;
      if (addr >= 0x3F00) {
        value = static_cast<u8>((palette_[palette_index(addr)] & 0x3F) | (io_latch_ & 0xC0));
        read_buffer_ = vram_read(static_cast<u16>(addr - 0x1000));  // nametable "under" the palette
        refresh_latch(value, 0x3F);  // only the six palette bits are driven
      } else {
        value = read_buffer_;
        read_buffer_ = vram_read(addr);
        refresh_latch(value, 0xFF);
      }
      v_ = static_cast<u16>((v_ + ((ctrl_ & 0x04) ? 32 : 1)) & 0x7FFF);
      notify_bus_address(v_);
      return value;
    }
    default:  // write-only registers read back the (decaying) latch
      return io_latch_;
  }
}

void Ppu::write_reg(unsigned reg, u8 value) {
  refresh_latch(value, 0xFF);
  switch (reg & 7) {
    case 0:  // PPUCTRL
      ctrl_ = value;
      t_ = static_cast<u16>((t_ & ~0x0C00) | ((value & 3) << 10));
      break;
    case 1:  // PPUMASK
      mask_ = value;
      break;
    case 3:  // OAMADDR
      oam_addr_ = value;
      break;
    case 4:  // OAMDATA
      oam_[oam_addr_++] = value;
      break;
    case 5:  // PPUSCROLL
      if (!w_) {
        t_ = static_cast<u16>((t_ & ~0x001F) | (value >> 3));
        fine_x_ = value & 7;
      } else {
        t_ = static_cast<u16>((t_ & ~0x73E0) | ((value & 7) << 12) | ((value & 0xF8) << 2));
      }
      w_ = !w_;
      break;
    case 6:  // PPUADDR
      if (!w_) {
        t_ = static_cast<u16>((t_ & 0x00FF) | ((value & 0x3F) << 8));
      } else {
        t_ = static_cast<u16>((t_ & 0xFF00) | value);
        v_ = t_;
        // The new address appears on the PPU's bus (outside rendering); boards
        // that watch A12 (MMC3) see it change.
        notify_bus_address(v_);
      }
      w_ = !w_;
      break;
    case 7:  // PPUDATA
      vram_write(v_, value);
      v_ = static_cast<u16>((v_ + ((ctrl_ & 0x04) ? 32 : 1)) & 0x7FFF);
      notify_bus_address(v_);
      break;
    default:  // $2002 is read-only
      break;
  }
}

void Ppu::serialize(Archive& ar) {
  ar.io(ctrl_);
  ar.io(mask_);
  ar.io(vblank_);
  ar.io(sprite0_hit_);
  ar.io(sprite_overflow_);
  ar.io(overflow_dot_);
  ar.io(last_2007_read_);
  ar.io(v_);
  ar.io(t_);
  ar.io(fine_x_);
  ar.io(w_);
  ar.io(read_buffer_);
  ar.io(io_latch_);
  ar.io(oam_addr_);
  ar.io(suppress_vbl_);
  ar.io(oam_);
  ar.io(nametable_);
  ar.io(palette_);
  ar.io(scanline_);
  ar.io(dot_);
  ar.io(frame_);
  ar.io(dot_clock_);
  ar.io(latch_refresh_);
  ar.io(bg_pattern_lo_);
  ar.io(bg_pattern_hi_);
  ar.io(bg_attr_lo_);
  ar.io(bg_attr_hi_);
  ar.io(nt_latch_);
  ar.io(at_latch_);
  ar.io(pt_lo_latch_);
  ar.io(pt_hi_latch_);
  ar.io(secondary_oam_);
  ar.io(sprite_count_);
  ar.io(sprite0_next_);
  ar.io(sprite0_line_);
  ar.io(sprites_);
  ar.io(sprite_addr_);
  ar.io(sprite_lo_);
  // The framebuffer is derived output, not machine state: it is not saved.
}

}  // namespace emu::nes
