#include "nes/core/ppu.h"

namespace emu::nes {

void Ppu::power_on() {
  ctrl_ = mask_ = 0;
  vblank_ = sprite0_hit_ = sprite_overflow_ = false;
  v_ = t_ = 0;
  fine_x_ = 0;
  w_ = false;
  read_buffer_ = io_latch_ = oam_addr_ = 0;
  oam_.fill(0);
  nametable_.fill(0);
  palette_.fill(0);
  scanline_ = dot_ = 0;
  frame_ = 0;
}

void Ppu::reset() {
  ctrl_ = mask_ = 0;
  w_ = false;
  read_buffer_ = 0;
  t_ = 0;
  fine_x_ = 0;
}

void Ppu::tick() {
  if (scanline_ == 241 && dot_ == 1) {
    vblank_ = true;
  } else if (scanline_ == 261 && dot_ == 1) {
    vblank_ = sprite0_hit_ = sprite_overflow_ = false;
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

// ---- VRAM address space ----------------------------------------------------

u16 Ppu::nametable_index(u16 addr) const {
  const unsigned a = (addr - 0x2000u) & 0x0FFF;
  const unsigned table = a >> 10;  // 0..3
  const unsigned offset = a & 0x3FF;
  unsigned page = table;  // FourScreen: 4 distinct pages
  switch (mapper_ ? mapper_->mirroring() : Mirroring::Horizontal) {
    case Mirroring::Horizontal: page = table >> 1; break;
    case Mirroring::Vertical: page = table & 1; break;
    case Mirroring::SingleLow: page = 0; break;
    case Mirroring::SingleHigh: page = 1; break;
    case Mirroring::FourScreen: break;
  }
  return static_cast<u16>((page << 10) | offset);
}

unsigned Ppu::palette_index(u16 addr) {
  unsigned i = addr & 0x1F;
  if ((i & 0x13) == 0x10) i &= ~0x10u;  // $3F10/14/18/1C mirror $3F00/04/08/0C
  return i;
}

u8 Ppu::vram_read(u16 addr) {
  addr &= 0x3FFF;
  if (addr < 0x2000) return mapper_ ? mapper_->ppu_read(addr) : 0;
  if (addr < 0x3F00) return nametable_[nametable_index(addr)];
  return palette_[palette_index(addr)];
}

void Ppu::vram_write(u16 addr, u8 value) {
  addr &= 0x3FFF;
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
  switch (reg & 7) {
    case 2: {  // PPUSTATUS
      const u8 value = static_cast<u8>((vblank_ ? 0x80 : 0) | (sprite0_hit_ ? 0x40 : 0) |
                                       (sprite_overflow_ ? 0x20 : 0) | (io_latch_ & 0x1F));
      // TODO(Milestone 9): a read on the exact dot the flag is set suppresses
      // the flag and the NMI (ppu_vbl_nmi tests).
      vblank_ = false;
      w_ = false;
      io_latch_ = value;
      return value;
    }
    case 4: {  // OAMDATA
      u8 value = oam_[oam_addr_];
      if ((oam_addr_ & 3) == 2) value &= 0xE3;  // attribute bits 2-4 do not exist
      io_latch_ = value;
      return value;
    }
    case 7: {  // PPUDATA: reads below the palette are delayed by one read
      const u16 addr = v_ & 0x3FFF;
      u8 value;
      if (addr >= 0x3F00) {
        value = static_cast<u8>((palette_[palette_index(addr)] & 0x3F) | (io_latch_ & 0xC0));
        read_buffer_ = vram_read(static_cast<u16>(addr - 0x1000));  // nametable "under" the palette
      } else {
        value = read_buffer_;
        read_buffer_ = vram_read(addr);
      }
      v_ = static_cast<u16>((v_ + ((ctrl_ & 0x04) ? 32 : 1)) & 0x7FFF);
      io_latch_ = value;
      return value;
    }
    default:  // write-only registers read back the latch
      return io_latch_;
  }
}

void Ppu::write_reg(unsigned reg, u8 value) {
  io_latch_ = value;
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
      }
      w_ = !w_;
      break;
    case 7:  // PPUDATA
      vram_write(v_, value);
      v_ = static_cast<u16>((v_ + ((ctrl_ & 0x04) ? 32 : 1)) & 0x7FFF);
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
  ar.io(v_);
  ar.io(t_);
  ar.io(fine_x_);
  ar.io(w_);
  ar.io(read_buffer_);
  ar.io(io_latch_);
  ar.io(oam_addr_);
  ar.io(oam_);
  ar.io(nametable_);
  ar.io(palette_);
  ar.io(scanline_);
  ar.io(dot_);
  ar.io(frame_);
}

}  // namespace emu::nes
