// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/ppu.h"

#include <algorithm>

#include "snes/core/cpu.h"

namespace emu::snes {

namespace {
constexpr u8 kVersion77 = 1;  // 5C77 (PPU1)
constexpr u8 kVersion78 = 3;  // 5C78 (PPU2), the last revision
}  // namespace

void Ppu::power() {
  vram_.fill(0);
  cgram_.fill(0);
  oam_.fill(0);
  regs_.fill(0);
  inidisp_ = 0x80;
  setini_ = 0;
  ppu1_mdr_ = ppu2_mdr_ = 0;
  vmain_ = 0;
  vaddr_ = 0;
  vram_latch_ = 0;
  cgaddr_ = 0;
  cg_high_ = false;
  cg_latch_ = 0;
  oam_reload_ = oam_addr_ = 0;
  oam_latch_ = 0;
  for (int i = 0; i < 4; ++i) bg_hofs_[i] = bg_vofs_[i] = 0;
  m7_hofs_ = m7_vofs_ = 0;
  bgofs_latch1_ = bgofs_latch2_ = m7_latch_ = 0;
  for (s16& m : m7_) m = 0;
  fixed_color_ = 0;
  std::fill(fb_.begin(), fb_.end(), 0u);
  std::fill(out256_.begin(), out256_.end(), 0u);
  out_ = out256_.data();
  out_width_ = 256;
  out_height_ = out_lines_ = 224;
  reset();
}

void Ppu::reset() {
  inidisp_ = 0x80;  // forced blank
  regs_[0x00] = inidisp_;
  hcounter_latch_ = vcounter_latch_ = 0;
  hlatch_high_ = vlatch_high_ = false;
  counters_latched_ = false;
  line_ = -1;
  line_x_ = 0;
  cg_beam_ = 0;
  display_on_line_ = -1;
  frame_interlace_ = interlace();
  frame_overscan_ = overscan();
  frame_hires_ = false;
  time_over_ = range_over_ = false;
  mosaic_y_ = 1;
  mosaic_count_ = 0;
}

u16 Ppu::vram_address() const {
  const u16 a = vaddr_;
  switch ((vmain_ >> 2) & 3) {  // the remappings for 2, 4 and 8 bpp tiles
    case 1: return u16((a & 0xFF00) | ((a & 0x001F) << 3) | ((a >> 5) & 7)) & 0x7FFF;
    case 2: return u16((a & 0xFE00) | ((a & 0x003F) << 3) | ((a >> 6) & 7)) & 0x7FFF;
    case 3: return u16((a & 0xFC00) | ((a & 0x007F) << 3) | ((a >> 7) & 7)) & 0x7FFF;
    default: return a & 0x7FFF;
  }
}

// VRAM can be written during vblank or forced blank only; in the picture the
// PPU owns its bus and the write is lost.
bool Ppu::vram_writable() const { return forced_blank() || cpu_->vcounter() >= vdisp(); }

void Ppu::vblank_start() {
  if (!forced_blank()) oam_addr_ = u16((oam_reload_ & 0x1FF) << 1);
}

void Ppu::latch_counters() {
  hcounter_latch_ = u16(cpu_->hdot());
  vcounter_latch_ = u16(cpu_->vcounter());
  counters_latched_ = true;
}

u8 Ppu::read(u8 reg, u8 cpu_mdr) {
  auto increment = [this] {
    static constexpr u16 kSteps[4] = {1, 32, 128, 128};
    vaddr_ = u16(vaddr_ + kSteps[vmain_ & 3]);
  };
  switch (reg & 0x3F) {
    case 0x34: case 0x35: case 0x36: {  // MPYL/M/H: M7A * the last byte written to M7B
      const s32 product = s32(m7_[0]) * s8(u16(m7_[1]) >> 8);
      return ppu1_mdr_ = u8(product >> (8 * (reg - 0x34)));
    }
    case 0x37:  // SLHV: latches the counters (if WRIO bit 7 allows); reads CPU open bus
      if (cpu_->counter_latch_enabled()) latch_counters();
      return cpu_mdr;
    case 0x38: {  // OAMDATAREAD
      catch_up();
      const u16 a = drawing_oam() ? oam_beam_address() : oam_addr_;
      ppu1_mdr_ = (a & 0x200) ? oam_[512 + (a & 0x1F)] : oam_[a];
      oam_addr_ = (oam_addr_ + 1) & 0x3FF;
      return ppu1_mdr_;
    }
    case 0x39:  // VMDATALREAD: the prefetched word; reloads when VMAIN increments on low
      ppu1_mdr_ = u8(vram_latch_);
      if (!(vmain_ & 0x80)) {
        vram_latch_ = vram_[vram_address()];
        increment();
      }
      return ppu1_mdr_;
    case 0x3A:  // VMDATAHREAD
      ppu1_mdr_ = u8(vram_latch_ >> 8);
      if (vmain_ & 0x80) {
        vram_latch_ = vram_[vram_address()];
        increment();
      }
      return ppu1_mdr_;
    case 0x3B: {  // CGDATAREAD: low, then high (bit 7: open bus)
      catch_up();
      const u16 c = cgram_[drawing_cgram() ? cg_beam_ : cgaddr_];
      if (!cg_high_) {
        ppu2_mdr_ = u8(c);
      } else {
        ppu2_mdr_ = u8(((c >> 8) & 0x7F) | (ppu2_mdr_ & 0x80));
        ++cgaddr_;
      }
      cg_high_ = !cg_high_;
      return ppu2_mdr_;
    }
    case 0x3C:  // OPHCT: low byte, then bit 8 (bits 1-7: open bus)
      ppu2_mdr_ = hlatch_high_ ? u8(((hcounter_latch_ >> 8) & 1) | (ppu2_mdr_ & 0xFE)) : u8(hcounter_latch_);
      hlatch_high_ = !hlatch_high_;
      return ppu2_mdr_;
    case 0x3D:  // OPVCT
      ppu2_mdr_ = vlatch_high_ ? u8(((vcounter_latch_ >> 8) & 1) | (ppu2_mdr_ & 0xFE)) : u8(vcounter_latch_);
      vlatch_high_ = !vlatch_high_;
      return ppu2_mdr_;
    case 0x3E:  // STAT77: time over, range over, version
      catch_up();  // (the flags of the lines drawn so far)
      ppu1_mdr_ = u8((time_over_ ? 0x80 : 0) | (range_over_ ? 0x40 : 0) | (ppu1_mdr_ & 0x10) | kVersion77);
      return ppu1_mdr_;
    case 0x3F: {  // STAT78: field, counters latched, PAL, version; resets the OPHCT/OPVCT flip-flops
      ppu2_mdr_ = u8((cpu_->field() ? 0x80 : 0) | (counters_latched_ ? 0x40 : 0) | (ppu2_mdr_ & 0x20) |
                     (cpu_->region() == Region::Pal ? 0x10 : 0) | kVersion78);
      hlatch_high_ = vlatch_high_ = false;
      if (cpu_->counter_latch_enabled()) counters_latched_ = false;
      return ppu2_mdr_;
    }
    default:
      return ppu1_mdr_;  // the write-only registers: PPU1 open bus
  }
}

void Ppu::write(u8 reg, u8 data) {
  reg &= 0x3F;
  catch_up();  // the pixels before this change are drawn with the old values
  regs_[reg] = data;
  auto increment = [this] {
    static constexpr u16 kSteps[4] = {1, 32, 128, 128};
    vaddr_ = u16(vaddr_ + kSteps[vmain_ & 3]);
  };
  // BGnHOFS / BGnVOFS share two latches (and BG1's, Mode 7's).
  auto hofs = [&](int bg) {
    bg_hofs_[bg] = u16((data << 8 | (bgofs_latch1_ & ~7) | (bgofs_latch2_ & 7)) & 0x3FF);
    bgofs_latch1_ = bgofs_latch2_ = data;
  };
  auto vofs = [&](int bg) {
    bg_vofs_[bg] = u16((data << 8 | bgofs_latch1_) & 0x3FF);
    bgofs_latch1_ = data;
  };
  switch (reg) {
    case 0x00:
      if ((inidisp_ & 0x80) && !(data & 0x80) && cpu_) {
        display_on_line_ = cpu_->vcounter();
        display_on_h_ = cpu_->hcounter();
      }
      inidisp_ = data;
      break;
    case 0x02:
      oam_reload_ = u16((oam_reload_ & 0x8100) | data);
      oam_addr_ = u16((oam_reload_ & 0x1FF) << 1);
      break;
    case 0x03:
      oam_reload_ = u16((oam_reload_ & 0x00FF) | (data & 1) << 8 | (data & 0x80) << 8);
      oam_addr_ = u16((oam_reload_ & 0x1FF) << 1);
      break;
    case 0x04: {  // OAMDATA: the low table takes words (the even byte waits in a latch)
      const u16 a = drawing_oam() ? oam_beam_address() | (oam_addr_ & 1) : oam_addr_;
      if (a & 0x200) {
        oam_[512 + (a & 0x1F)] = data;
      } else if (!(a & 1)) {
        oam_latch_ = data;
      } else {
        oam_[a - 1] = oam_latch_;
        oam_[a] = data;
      }
      oam_addr_ = (oam_addr_ + 1) & 0x3FF;
      break;
    }
    case 0x0D:
      m7_hofs_ = u16(data << 8 | m7_latch_);
      m7_latch_ = data;
      hofs(0);
      break;
    case 0x0E:
      m7_vofs_ = u16(data << 8 | m7_latch_);
      m7_latch_ = data;
      vofs(0);
      break;
    case 0x0F: hofs(1); break;
    case 0x10: vofs(1); break;
    case 0x11: hofs(2); break;
    case 0x12: vofs(2); break;
    case 0x13: hofs(3); break;
    case 0x14: vofs(3); break;
    case 0x15: vmain_ = data; break;
    case 0x16:
      vaddr_ = u16((vaddr_ & 0xFF00) | data);
      vram_latch_ = vram_[vram_address()];  // (an address write prefetches)
      break;
    case 0x17:
      vaddr_ = u16((vaddr_ & 0x00FF) | data << 8);
      vram_latch_ = vram_[vram_address()];
      break;
    case 0x18:
      if (vram_writable()) {
        u16& w = vram_[vram_address()];
        w = u16((w & 0xFF00) | data);
      }
      if (!(vmain_ & 0x80)) increment();
      break;
    case 0x19:
      if (vram_writable()) {
        u16& w = vram_[vram_address()];
        w = u16((w & 0x00FF) | data << 8);
      }
      if (vmain_ & 0x80) increment();
      break;
    case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20:
      m7_[reg - 0x1B] = s16(data << 8 | m7_latch_);
      m7_latch_ = data;
      break;
    case 0x21:
      cgaddr_ = data;
      cg_high_ = false;
      break;
    case 0x22:
      if (!cg_high_) {
        cg_latch_ = data;
      } else {
        cgram_[drawing_cgram() ? cg_beam_ : cgaddr_] = u16((data & 0x7F) << 8 | cg_latch_);
        ++cgaddr_;
      }
      cg_high_ = !cg_high_;
      break;
    case 0x32: {  // COLDATA: the fixed colour's channels picked by bits 5-7
      const u16 v = data & 0x1F;
      if (data & 0x20) fixed_color_ = u16((fixed_color_ & ~0x001F) | v);
      if (data & 0x40) fixed_color_ = u16((fixed_color_ & ~0x03E0) | v << 5);
      if (data & 0x80) fixed_color_ = u16((fixed_color_ & ~0x7C00) | v << 10);
      break;
    }
    case 0x33: setini_ = data; break;
    default: break;  // (kept in regs_ for the renderer)
  }
}

void Ppu::serialize(Archive& ar) {
  ar.io(vram_);
  ar.io(cgram_);
  ar.io(oam_);
  ar.io(regs_);
  ar.io(inidisp_);
  ar.io(setini_);
  ar.io(ppu1_mdr_);
  ar.io(ppu2_mdr_);
  ar.io(vmain_);
  ar.io(vaddr_);
  ar.io(vram_latch_);
  ar.io(cgaddr_);
  ar.io(cg_high_);
  ar.io(cg_latch_);
  ar.io(oam_reload_);
  ar.io(oam_addr_);
  ar.io(oam_latch_);
  ar.io(bg_hofs_);
  ar.io(bg_vofs_);
  ar.io(m7_hofs_);
  ar.io(m7_vofs_);
  ar.io(bgofs_latch1_);
  ar.io(bgofs_latch2_);
  ar.io(m7_latch_);
  ar.io(m7_);
  ar.io(hcounter_latch_);
  ar.io(vcounter_latch_);
  ar.io(hlatch_high_);
  ar.io(vlatch_high_);
  ar.io(counters_latched_);
  ar.io(fixed_color_);
  ar.io(time_over_);
  ar.io(range_over_);
  ar.io(mosaic_y_);
  ar.io(mosaic_count_);
  ar.io(frame_interlace_);
  ar.io(frame_overscan_);
  ar.io(frame_hires_);
  ar.io(cg_beam_);
  ar.io(display_on_line_);
  ar.io(display_on_h_);
  if (ar.loading()) line_ = -1;  // (the line in progress is drawn again from its start)
}

}  // namespace emu::snes
