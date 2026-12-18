// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/sa1.h"

#include <algorithm>

namespace emu::snes {

void Sa1::power(bool pal) {
  pal_ = pal;
  s_ = State{};
  iram_.fill(0);
  clock_ = 0;
  mdr_ = 0;
  update_irqs();
}

void Sa1::reset() {
  // (The registers return to their power-on values; I-RAM keeps its contents.)
  s_ = State{};
  update_irqs();
}

// --- the Super MMC ---------------------------------------------------------

// $00-$1F/$20-$3F/$80-$9F/$A0-$BF:8000-FFFF and $C0-$CF/$D0-$DF/$E0-$EF/
// $F0-$FF are windows C, D, E, F. Each shows the 1 MiB its register picks; in
// the LoROM banks only with the register's bit 7, else the 1 MiB that matches
// the window's place (C: the first, D: the second, ...).
u8 Sa1::rom_read(u32 addr) const {
  if (rom_.empty()) return 0;
  const bool lo = !(addr & 0x400000);
  const u32 lin = lo ? (addr & 0x800000) >> 2 | (addr & 0x3F0000) >> 1 | (addr & 0x7FFF) : addr & 0x3FFFFF;
  const u32 w = lin >> 20;
  const u32 off = (lo && !s_.mmc_mode[w]) ? lin : (u32(s_.mmc[w]) << 20 | (lin & 0xFFFFF));
  return rom_[off % rom_.size()];
}

// --- BW-RAM as a bitmap: 4 bits per pixel (two per byte, the low nibble
// first) or 2 (four per byte, the low bits first) ----------------------------

u8 Sa1::bitmap_read(u32 pixel) const {
  if (s_.bbf) return u8(bw_read(pixel >> 2) >> ((pixel & 3) * 2) & 3);
  return u8(bw_read(pixel >> 1) >> ((pixel & 1) * 4) & 15);
}

void Sa1::bitmap_write(u32 pixel, u8 v) {
  if (s_.bbf) {
    const int shift = int(pixel & 3) * 2;
    bw_write(pixel >> 2, u8((bw_read(pixel >> 2) & ~(3 << shift)) | (v & 3) << shift));
  } else {
    const int shift = int(pixel & 1) * 4;
    bw_write(pixel >> 1, u8((bw_read(pixel >> 1) & ~(15 << shift)) | (v & 15) << shift));
  }
}

// --- the SNES's side ---------------------------------------------------------

bool Sa1::snes_read(u32 addr, u8& value) {
  const u32 bank = (addr >> 16) & 0xFF, a = addr & 0xFFFF;
  if (!(bank & 0x40)) {
    if (a >= 0x2200 && a < 0x2400) {
      if (a == 0x2300) {  // SFR
        value = u8(s_.cpu_irqfl << 7 | s_.cpu_ivsw << 6 | s_.chdma_irqfl << 5 | s_.cpu_nvsw << 4 | s_.cmeg);
        return true;
      }
      if (a == 0x230E) {  // VC: the chip's version
        value = 0x23;
        return true;
      }
      return false;
    }
    if (a >= 0x3000 && a < 0x3800) {
      value = iram_[a & 0x7FF];
      return true;
    }
    if (a >= 0x6000 && a < 0x8000) {
      if (bwram_.empty()) return false;
      const u32 off = u32(s_.sbm) * 0x2000 + (a & 0x1FFF);
      value = s_.cc1_active ? dma_cc1_read(off) : bw_read(off);
      return true;
    }
    if (a < 0x8000) return false;
    if (bank == 0x00 && a >= 0xFFE0) {  // the SNES's vectors, which the SA-1 can replace
      if (s_.cpu_nvsw && (a == 0xFFEA || a == 0xFFEB)) {
        value = u8(s_.snv >> ((a & 1) * 8));
        return true;
      }
      if (s_.cpu_ivsw && (a == 0xFFEE || a == 0xFFEF)) {
        value = u8(s_.siv >> ((a & 1) * 8));
        return true;
      }
    }
    value = rom_read(addr);
    return !rom_.empty();
  }
  if ((bank & 0xF0) == 0x40) {
    if (bwram_.empty()) return false;
    const u32 off = addr & 0xFFFFF;
    value = s_.cc1_active ? dma_cc1_read(off) : bw_read(off);
    return true;
  }
  if ((bank & 0xC0) == 0xC0) {
    value = rom_read(addr);
    return !rom_.empty();
  }
  return false;
}

void Sa1::snes_write(u32 addr, u8 data) {
  const u32 bank = (addr >> 16) & 0xFF, a = addr & 0xFFFF;
  if (!(bank & 0x40)) {
    if (a >= 0x2200 && a < 0x2300) io_write(u16(a), data);
    else if (a >= 0x3000 && a < 0x3800) {
      if (iram_writable(u16(a & 0x7FF), false)) iram_[a & 0x7FF] = data;
    } else if (a >= 0x6000 && a < 0x8000) bw_write(u32(s_.sbm) * 0x2000 + (a & 0x1FFF), data);
    return;
  }
  if ((bank & 0xF0) == 0x40) bw_write(addr & 0xFFFFF, data);
}

// --- the SA-1's own bus --------------------------------------------------------

u8 Sa1::read(u32 addr, W65816::Cycle) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (!(bank & 0x40)) {
    if (a < 0x0800 || (a >= 0x3000 && a < 0x3800)) {
      tick(2);
      return mdr_ = iram_[a & 0x7FF];
    }
    if (a >= 0x2200 && a < 0x2400) {
      tick(2);
      return mdr_ = io_read(u16(a), true);
    }
    if (a >= 0x6000 && a < 0x8000) {
      tick(4);
      if (bwram_.empty()) return mdr_;
      if (s_.bmap & 0x80) return mdr_ = bitmap_read(u32(s_.bmap & 0x7F) * 0x2000 + (a & 0x1FFF));
      return mdr_ = bw_read(u32(s_.bmap & 0x1F) * 0x2000 + (a & 0x1FFF));
    }
    if (a >= 0x8000) {
      tick(2);
      if (bank == 0x00 && a >= 0xFFE0) {  // its own vectors: from the registers
        if (a == 0xFFEA || a == 0xFFEB) return mdr_ = u8(s_.cnv >> ((a & 1) * 8));
        if (a == 0xFFEE || a == 0xFFEF) return mdr_ = u8(s_.civ >> ((a & 1) * 8));
        if (a == 0xFFFC || a == 0xFFFD) return mdr_ = u8(s_.crv >> ((a & 1) * 8));
      }
      return mdr_ = rom_read(addr);
    }
    tick(2);
    return mdr_;
  }
  if ((bank & 0xC0) == 0xC0) {
    tick(2);
    return mdr_ = rom_read(addr);
  }
  if ((bank & 0xF0) == 0x40) {
    tick(4);
    return bwram_.empty() ? mdr_ : (mdr_ = bw_read(addr & 0xFFFFF));
  }
  if ((bank & 0xF0) == 0x60) {
    tick(4);
    return bwram_.empty() ? mdr_ : (mdr_ = bitmap_read(addr & 0xFFFFF));
  }
  tick(2);
  return mdr_;
}

void Sa1::write(u32 addr, u8 value) {
  mdr_ = value;
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (!(bank & 0x40)) {
    if (a < 0x0800 || (a >= 0x3000 && a < 0x3800)) {
      tick(2);
      if (iram_writable(u16(a & 0x7FF), true)) iram_[a & 0x7FF] = value;
      return;
    }
    if (a >= 0x2200 && a < 0x2300) {
      tick(2);
      io_write(u16(a), value);
      return;
    }
    if (a >= 0x6000 && a < 0x8000) {
      tick(4);
      if (s_.bmap & 0x80) bitmap_write(u32(s_.bmap & 0x7F) * 0x2000 + (a & 0x1FFF), value);
      else bw_write(u32(s_.bmap & 0x1F) * 0x2000 + (a & 0x1FFF), value);
      return;
    }
    tick(2);
    return;
  }
  if ((bank & 0xF0) == 0x40) {
    tick(4);
    bw_write(addr & 0xFFFFF, value);
    return;
  }
  if ((bank & 0xF0) == 0x60) {
    tick(4);
    bitmap_write(addr & 0xFFFFF, value);
    return;
  }
  tick(2);
}

// --- time and the timer --------------------------------------------------------

void Sa1::tick(int clocks) {
  clock_ += u64(clocks);
  const u32 lines = pal_ ? 312 : 262;
  if (!s_.hen && !s_.ven) {  // (no IRQ to look for: just count)
    if (!s_.hvselb) {
      const u32 h = s_.hcounter + u32(clocks);
      s_.vcounter = (s_.vcounter + h / 1364) % lines;
      s_.hcounter = h % 1364;
    } else {
      s_.hcounter += u32(clocks);
      s_.vcounter = (s_.vcounter + (s_.hcounter >> 11)) & 0x1FF;
      s_.hcounter &= 0x7FF;
    }
    return;
  }
  for (int i = 0; i < clocks; i += 2) {
    s_.hcounter += 2;
    if (!s_.hvselb) {  // H/V: 1364 clocks a line, as the PPU's lines
      if (s_.hcounter >= 1364) {
        s_.hcounter = 0;
        if (++s_.vcounter >= lines) s_.vcounter = 0;
      }
    } else {  // linear: an 18-bit count
      s_.vcounter = (s_.vcounter + (s_.hcounter >> 11)) & 0x1FF;
      s_.hcounter &= 0x7FF;
    }
    bool fire = false;
    const u32 h = u32(s_.hcnt) << 2;
    if (s_.hen && s_.ven) fire = s_.vcounter == s_.vcnt && s_.hcounter == h;
    else if (s_.hen) fire = s_.hcounter == h;
    else fire = s_.vcounter == s_.vcnt && s_.hcounter == 0;
    if (fire) {
      s_.timer_irqfl = true;
      update_irqs();
    }
  }
}

void Sa1::run_until(u64 master) {
  while (clock_ < master) {
    if (!running()) {
      const u64 gap = master - clock_;
      tick(int(std::min<u64>(gap + (gap & 1), 1 << 20)));
      continue;
    }
    if (s_.start) {  // (out of reset: from CRV)
      s_.start = false;
      core_.reset();
      continue;
    }
    core_.step();
  }
}

void Sa1::update_irqs() {
  core_.set_irq((s_.sa1_irqfl && s_.sa1_irqen) || (s_.timer_irqfl && s_.timer_irqen) ||
                (s_.dma_irqfl && s_.dma_irqen));
}

// --- registers -----------------------------------------------------------------

namespace {
u32 set_byte(u32 v, int n, u8 b) { return (v & ~(0xFFu << (n * 8))) | u32(b) << (n * 8); }
}  // namespace

u8 Sa1::io_read(u16 addr, bool sa1_side) {
  if (!sa1_side) return mdr_;
  switch (addr) {
    case 0x2301:  // CFR
      return u8(s_.sa1_irqfl << 7 | s_.timer_irqfl << 6 | s_.dma_irqfl << 5 | s_.sa1_nmifl << 4 | s_.smeg);
    case 0x2302:  // HCR (reading it latches both counters)
      s_.hcr = u16(s_.hcounter >> 2);
      s_.vcr = u16(s_.vcounter);
      return u8(s_.hcr);
    case 0x2303: return u8(s_.hcr >> 8);
    case 0x2304: return u8(s_.vcr);
    case 0x2305: return u8(s_.vcr >> 8);
    case 0x2306: case 0x2307: case 0x2308: case 0x2309: case 0x230A:  // MR
      return u8(s_.mr >> ((addr - 0x2306) * 8));
    case 0x230B: return u8(s_.overflow << 7);  // OF
    case 0x230C:
    case 0x230D: {  // VDP: 16 bits from the bit position; reading the high byte steps on
      u32 v = 0;
      for (u32 i = 0; i < 3; ++i) {
        const u32 at = (s_.va + i) & 0xFFFFFF, bank = at >> 16, a = at & 0xFFFF;
        u8 b = 0;
        if ((!(bank & 0x40) && a >= 0x8000) || (bank & 0xC0) == 0xC0) b = rom_read(at);
        else if (!(bank & 0x40) && (a < 0x0800 || (a >= 0x3000 && a < 0x3800))) b = iram_[a & 0x7FF];
        else if ((bank & 0xF0) == 0x40) b = bw_read(at & 0xFFFFF);
        v |= u32(b) << (i * 8);
      }
      v >>= s_.vbit;
      if (addr == 0x230D && s_.hl) {
        s_.vbit = u8(s_.vbit + s_.vb);
        s_.va = (s_.va + (s_.vbit >> 3)) & 0xFFFFFF;
        s_.vbit &= 7;
      }
      return u8(addr == 0x230C ? v : v >> 8);
    }
    default: return mdr_;
  }
}

void Sa1::io_write(u16 addr, u8 data) {
  switch (addr) {
    case 0x2200: {  // CCNT
      const bool was_reset = s_.resb;
      s_.rdyb = data & 0x40;
      s_.resb = data & 0x20;
      s_.smeg = data & 0x0F;
      if (data & 0x80) s_.sa1_irqfl = true;
      if (data & 0x10) {
        s_.sa1_nmifl = true;
        if (s_.sa1_nmien) core_.nmi();
      }
      if (was_reset && !s_.resb) s_.start = true;
      update_irqs();
      break;
    }
    case 0x2201:  // SIE
      s_.cpu_irqen = data & 0x80;
      s_.chdma_irqen = data & 0x20;
      break;
    case 0x2202:  // SIC
      if (data & 0x80) s_.cpu_irqfl = false;
      if (data & 0x20) s_.chdma_irqfl = false;
      break;
    case 0x2203: s_.crv = u16((s_.crv & 0xFF00) | data); break;
    case 0x2204: s_.crv = u16((s_.crv & 0x00FF) | data << 8); break;
    case 0x2205: s_.cnv = u16((s_.cnv & 0xFF00) | data); break;
    case 0x2206: s_.cnv = u16((s_.cnv & 0x00FF) | data << 8); break;
    case 0x2207: s_.civ = u16((s_.civ & 0xFF00) | data); break;
    case 0x2208: s_.civ = u16((s_.civ & 0x00FF) | data << 8); break;
    case 0x2209:  // SCNT
      if (data & 0x80) s_.cpu_irqfl = true;
      s_.cpu_ivsw = data & 0x40;
      s_.cpu_nvsw = data & 0x10;
      s_.cmeg = data & 0x0F;
      break;
    case 0x220A:  // CIE
      s_.sa1_irqen = data & 0x80;
      s_.timer_irqen = data & 0x40;
      s_.dma_irqen = data & 0x20;
      s_.sa1_nmien = data & 0x10;
      update_irqs();
      break;
    case 0x220B:  // CIC
      if (data & 0x80) s_.sa1_irqfl = false;
      if (data & 0x40) s_.timer_irqfl = false;
      if (data & 0x20) s_.dma_irqfl = false;
      if (data & 0x10) s_.sa1_nmifl = false;
      update_irqs();
      break;
    case 0x220C: s_.snv = u16((s_.snv & 0xFF00) | data); break;
    case 0x220D: s_.snv = u16((s_.snv & 0x00FF) | data << 8); break;
    case 0x220E: s_.siv = u16((s_.siv & 0xFF00) | data); break;
    case 0x220F: s_.siv = u16((s_.siv & 0x00FF) | data << 8); break;
    case 0x2210:  // TMC
      s_.hvselb = data & 0x80;
      s_.ven = data & 0x02;
      s_.hen = data & 0x01;
      break;
    case 0x2211: s_.hcounter = s_.vcounter = 0; break;  // CTR
    case 0x2212: s_.hcnt = u16((s_.hcnt & 0x100) | data); break;
    case 0x2213: s_.hcnt = u16((s_.hcnt & 0x0FF) | (data & 1) << 8); break;
    case 0x2214: s_.vcnt = u16((s_.vcnt & 0x100) | data); break;
    case 0x2215: s_.vcnt = u16((s_.vcnt & 0x0FF) | (data & 1) << 8); break;
    case 0x2220: case 0x2221: case 0x2222: case 0x2223:  // CXB-FXB
      s_.mmc[addr & 3] = data & 7;
      s_.mmc_mode[addr & 3] = data & 0x80;
      break;
    case 0x2224: s_.sbm = data & 0x1F; break;  // BMAPS
    case 0x2225: s_.bmap = data; break;        // BMAP
    case 0x2229: s_.siwp = data; break;
    case 0x222A: s_.ciwp = data; break;
    case 0x2230:  // DCNT
      s_.dmaen = data & 0x80;
      s_.dprio = data & 0x40;
      s_.cden = data & 0x20;
      s_.cdsel = data & 0x10;
      s_.dd = data & 0x04;
      s_.sd = data & 0x03;
      if (!s_.dmaen) s_.cc2_line = 0;
      break;
    case 0x2231:  // CDMA
      s_.dmacb = std::min<u8>(data & 3, 2);
      s_.dmasize = std::min<u8>((data >> 2) & 7, 5);
      if (data & 0x80) s_.cc1_active = false;  // (the end of a type 1 conversion)
      break;
    case 0x2232: case 0x2233: case 0x2234: s_.dsa = set_byte(s_.dsa, addr - 0x2232, data); break;
    case 0x2235: s_.dda = set_byte(s_.dda, 0, data); break;
    case 0x2236:
      s_.dda = set_byte(s_.dda, 1, data);
      if (s_.dmaen) {
        if (!s_.cden && !s_.dd) dma_normal();  // to I-RAM: starts on the middle byte
        else if (s_.cden && s_.cdsel) {        // type 1 conversion: the SNES's DMA may begin
          s_.cc1_active = true;
          s_.chdma_irqfl = true;
        }
      }
      break;
    case 0x2237:
      s_.dda = set_byte(s_.dda, 2, data);
      if (s_.dmaen && !s_.cden && s_.dd) dma_normal();  // to BW-RAM: on the high byte
      break;
    case 0x2238: s_.dtc = u16((s_.dtc & 0xFF00) | data); break;
    case 0x2239: s_.dtc = u16((s_.dtc & 0x00FF) | data << 8); break;
    case 0x223F: s_.bbf = data & 0x80; break;  // BBF
    case 0x2250:  // MCNT
      s_.md = data & 0x01;
      s_.acm = data & 0x02;
      if (s_.acm) {
        s_.mr = 0;
        s_.overflow = false;
      }
      break;
    case 0x2251: s_.ma = u16((s_.ma & 0xFF00) | data); break;
    case 0x2252: s_.ma = u16((s_.ma & 0x00FF) | data << 8); break;
    case 0x2253: s_.mb = u16((s_.mb & 0xFF00) | data); break;
    case 0x2254:
      s_.mb = u16((s_.mb & 0x00FF) | data << 8);
      if (!s_.md) {
        const s64 p = s64(s16(s_.ma)) * s16(s_.mb);
        if (!s_.acm) s_.mr = u64(u32(p));  // signed 16 x 16: 32 bits
        else {                             // multiply-accumulate: 40 bits
          s_.mr += u64(p);
          if (s_.mr >= (u64(1) << 40)) s_.overflow = true;
          s_.mr &= (u64(1) << 40) - 1;
        }
        s_.mb = 0;
      } else {  // signed dividend / unsigned divisor: remainder (>= 0) and quotient
        if (s_.mb == 0) s_.mr = 0;
        else {
          const s32 dividend = s16(s_.ma), divisor = s_.mb;
          const s32 rem = ((dividend % divisor) + divisor) % divisor;
          const s32 quot = (dividend - rem) / divisor;
          s_.mr = u64(u32(u16(rem)) << 16 | u16(quot));
        }
        s_.ma = 0;
        s_.mb = 0;
      }
      break;
    case 0x2258:  // VBD
      s_.hl = data & 0x80;
      s_.vb = data & 0x0F ? u8(data & 0x0F) : u8(16);
      if (!s_.hl) {  // fixed mode: each write steps on
        s_.vbit = u8(s_.vbit + s_.vb);
        s_.va = (s_.va + (s_.vbit >> 3)) & 0xFFFFFF;
        s_.vbit &= 7;
      }
      break;
    case 0x2259: s_.va = set_byte(s_.va, 0, data); break;
    case 0x225A: s_.va = set_byte(s_.va, 1, data); break;
    case 0x225B:
      s_.va = set_byte(s_.va, 2, data);
      s_.vbit = 0;
      break;
    default:
      if (addr >= 0x2240 && addr < 0x2250) {  // BRF: type 2 conversion, a row per 8 pixels
        s_.brf[addr & 15] = data;
        if ((addr & 7) == 7 && s_.dmaen && s_.cden && !s_.cdsel) dma_cc2();
      }
      break;
  }
}

// --- DMA ---------------------------------------------------------------------

// ROM, BW-RAM or I-RAM to I-RAM or BW-RAM (not to itself), DTC bytes; the SA-1
// waits meanwhile.
void Sa1::dma_normal() {
  const bool same = (s_.sd == 1 && s_.dd) || (s_.sd == 2 && !s_.dd);
  while (s_.dtc) {
    --s_.dtc;
    const u32 src = s_.dsa, dst = s_.dda;
    s_.dsa = (s_.dsa + 1) & 0xFFFFFF;
    s_.dda = (s_.dda + 1) & 0xFFFFFF;
    if (same) {
      tick(2);
      continue;
    }
    u8 v = mdr_;
    switch (s_.sd) {
      case 0: {
        const u32 bank = src >> 16;
        tick(2);
        if ((!(bank & 0x40) && (src & 0x8000)) || (bank & 0xC0) == 0xC0) v = rom_read(src);
        break;
      }
      case 1: tick(4); v = bw_read(src & 0x3FFFF); break;
      default: tick(2); v = iram_[src & 0x7FF]; break;
    }
    if (s_.dd) {
      tick(4);
      bw_write(dst & 0x3FFFF, v);
    } else {
      tick(2);
      iram_[dst & 0x7FF] = v;
    }
  }
  s_.dma_irqfl = true;
  update_irqs();
}

// Type 1: the SNES's DMA reads the bitmap (DSA, in BW-RAM) as tiles. At each
// tile's first byte the SA-1 converts the tile into I-RAM at DDA; the SNES
// reads it from there. The bitmap is (8 << dmasize) pixels wide, in tiles of
// 2, 4 or 8 bits per pixel (DMACB 2, 1, 0).
u8 Sa1::dma_cc1_read(u32 offset) {
  const u32 size = u32(bwram_.size());
  const u32 charmask = (1u << (6 - s_.dmacb)) - 1;
  if ((offset & charmask) == 0) {
    const u32 bpp = 2u << (2 - s_.dmacb);  // bytes per row of 8 pixels
    const u32 bpl = (8u << s_.dmasize) >> s_.dmacb;
    const u32 tile = ((offset - s_.dsa) % size) >> (6 - s_.dmacb);
    const u32 ty = tile >> s_.dmasize, tx = tile & ((1u << s_.dmasize) - 1);
    u32 bw = s_.dsa + ty * 8 * bpl + tx * bpp;
    for (u32 y = 0; y < 8; ++y, bw += bpl) {
      u64 data = 0;
      for (u32 b = 0; b < bpp; ++b) data |= u64(bw_read((bw + b) % size)) << (b * 8);
      u8 out[8] = {};
      for (u32 x = 0; x < 8; ++x) {
        for (u32 plane = 0; plane < (8u >> s_.dmacb); ++plane) {
          out[plane] |= u8((data & 1) << (7 - x));
          data >>= 1;
        }
      }
      for (u32 b = 0; b < bpp; ++b) iram_[(s_.dda + (y << 1) + ((b & 6) << 3) + (b & 1)) & 0x7FF] = out[b];
    }
  }
  return iram_[(s_.dda + (offset & charmask)) & 0x7FF];
}

// Type 2: the SA-1 writes 8 pixels (one byte each) to BRF; they become one
// row of a tile in I-RAM at DDA. 16 rows: two tiles' worth, alternating
// halves of BRF.
void Sa1::dma_cc2() {
  const u8* brf = &s_.brf[(s_.cc2_line & 1) << 3];
  const u32 bpp = 2u << (2 - s_.dmacb);
  u32 address = s_.dda & 0x7FF;
  address &= ~((1u << (7 - s_.dmacb)) - 1);
  address += (s_.cc2_line & 8) * bpp;
  address += (s_.cc2_line & 7) * 2;
  for (u32 b = 0; b < bpp; ++b) {
    u8 out = 0;
    for (u32 bit = 0; bit < 8; ++bit) out |= u8(((brf[bit] >> b) & 1) << (7 - bit));
    iram_[(address + ((b & 6) << 3) + (b & 1)) & 0x7FF] = out;
  }
  s_.cc2_line = (s_.cc2_line + 1) & 15;
}

void Sa1::serialize(Archive& ar) {
  core_.serialize(ar);
  ar.io(iram_);
  ar.io(clock_);
  ar.io(mdr_);
  ar.io(s_);
  ar.io(pal_);
  update_irqs();
}

}  // namespace emu::snes
