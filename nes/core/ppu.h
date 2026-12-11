#pragma once
#include <array>

#include "common/archive.h"
#include "nes/core/mapper.h"

namespace emu::nes {

// 2C02 PPU. Milestone 3 scope: exact dot timing (341 x 262, vblank flag, NMI
// output, odd-frame skip) and the full CPU-visible register file with VRAM,
// palette and OAM. There is no rendering yet (Milestone 4).
class Ppu {
 public:
  static constexpr int kDotsPerLine = 341;
  static constexpr int kLines = 262;

  void attach(Mapper* mapper) { mapper_ = mapper; }  // not owned; may be null
  void power_on();
  void reset();   // the reset button: clears registers, keeps VRAM/OAM and the beam position
  void tick();    // one PPU dot (three per CPU cycle)

  u8 read_reg(unsigned reg);              // reg = CPU address & 7
  void write_reg(unsigned reg, u8 value);

  bool nmi_line() const { return vblank_ && (ctrl_ & 0x80); }
  bool rendering_enabled() const { return (mask_ & 0x18) != 0; }

  // Position of the next dot to be processed (what Nintendulator logs show).
  int scanline() const { return scanline_; }
  int dot() const { return dot_; }
  u64 frame() const { return frame_; }

  const std::array<u8, 256>& oam() const { return oam_; }

  void serialize(Archive& ar);

 private:
  u8 vram_read(u16 addr);
  void vram_write(u16 addr, u8 value);
  u16 nametable_index(u16 addr) const;
  static unsigned palette_index(u16 addr);

  Mapper* mapper_ = nullptr;

  // Registers
  u8 ctrl_ = 0, mask_ = 0;
  bool vblank_ = false, sprite0_hit_ = false, sprite_overflow_ = false;
  u16 v_ = 0, t_ = 0;  // current / temporary VRAM address (loopy registers)
  u8 fine_x_ = 0;
  bool w_ = false;     // first/second write toggle, shared by $2005 and $2006
  u8 read_buffer_ = 0;
  u8 io_latch_ = 0;    // the PPU's open-bus latch (decay not modeled)
  u8 oam_addr_ = 0;

  std::array<u8, 256> oam_{};
  std::array<u8, 4096> nametable_{};  // 2 KB mirrored by the mapper, or 4 KB four-screen
  std::array<u8, 32> palette_{};

  // Beam
  s32 scanline_ = 0;
  s32 dot_ = 0;
  u64 frame_ = 0;
};

}  // namespace emu::nes
