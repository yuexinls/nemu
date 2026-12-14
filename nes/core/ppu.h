#pragma once
#include <array>
#include <vector>

#include "common/archive.h"
#include "nes/core/mapper.h"

namespace emu::nes {

// 2C02 PPU: dot-exact frame timing (341 x 262, vblank flag, NMI output,
// odd-frame skip), the CPU-visible register file, and a per-dot rendering
// pipeline (background fetches into shift registers, sprite evaluation and
// fetch, priority mux, sprite-0 hit).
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
  // True while the PPU is fetching for the picture (visible lines + pre-render line),
  // when it, not the CPU, drives the VRAM address bus.
  bool fetching() const { return rendering_enabled() && (scanline_ < 240 || scanline_ == 261); }

  // Position of the next dot to be processed (what Nintendulator logs show).
  int scanline() const { return scanline_; }
  int dot() const { return dot_; }
  u64 frame() const { return frame_; }

  const std::array<u8, 256>& oam() const { return oam_; }
  // 256x240, 0x00RRGGBB. Complete once scanline 239 has been processed.
  const u32* framebuffer() const { return framebuffer_.data(); }
  static u32 palette_rgb(u8 color) ;  // 6-bit master-palette index -> 0x00RRGGBB
  static constexpr int kWidth = 256;
  static constexpr int kHeight = 240;
  // Side-effect-free view of nametable RAM ($2000-$2FFF), for debuggers and for
  // reading the text that test ROMs print on screen.
  u8 peek_nametable(u16 addr) const { return nametable_[nametable_index(addr)]; }

  void serialize(Archive& ar);

 private:
  // rendering
  void render_pipeline();
  void emit_pixel();
  void shift_background();
  void load_background();
  void increment_x();
  void increment_y();
  void evaluate_sprites();
  void fetch_sprite_low(int slot);   // dots 261, 269, ...: pattern low byte (address goes on the bus here)
  void fetch_sprite_high(int slot);  // dots 263, 271, ...: pattern high byte, unit becomes ready

  u8 vram_read(u16 addr);
  void vram_write(u16 addr, u8 value);
  u16 nametable_index(u16 addr) const;
  static unsigned palette_index(u16 addr);
  void decay_latch();
  void notify_bus_address(u16 addr) {
    if (mapper_ && mapper_->wants_ppu_address() && !fetching()) mapper_->ppu_address(addr & 0x3FFF, dot_clock_);
  }
  void refresh_latch(u8 value, u8 mask);  // refresh the bits in `mask` with `value`

  Mapper* mapper_ = nullptr;

  // Registers
  u8 ctrl_ = 0, mask_ = 0;
  bool vblank_ = false, sprite0_hit_ = false, sprite_overflow_ = false;
  u16 v_ = 0, t_ = 0;  // current / temporary VRAM address (loopy registers)
  u8 fine_x_ = 0;
  bool w_ = false;     // first/second write toggle, shared by $2005 and $2006
  u8 read_buffer_ = 0;
  // The PPU's open-bus "decay register": every bit is refreshed individually and
  // a bit not refreshed with a 1 for ~600 ms decays to 0.
  u8 io_latch_ = 0;
  std::array<u64, 8> latch_refresh_{};  // dot_clock_ value of each bit's last refresh with a 1
  u8 oam_addr_ = 0;
  bool suppress_vbl_ = false;  // $2002 read one dot before VBL: the flag is never set this frame

  std::array<u8, 256> oam_{};
  std::array<u8, 4096> nametable_{};  // 2 KB mirrored by the mapper, or 4 KB four-screen
  std::array<u8, 32> palette_{};

  // Background pipeline: 16-bit pattern/attribute shifters fed by 4 fetch latches.
  u16 bg_pattern_lo_ = 0, bg_pattern_hi_ = 0;
  u16 bg_attr_lo_ = 0, bg_attr_hi_ = 0;
  u8 nt_latch_ = 0, at_latch_ = 0, pt_lo_latch_ = 0, pt_hi_latch_ = 0;

  // Sprites: secondary OAM for the next line, and 8 output units for this one.
  std::array<u8, 32> secondary_oam_{};
  u8 sprite_count_ = 0;       // sprites found for the next line
  bool sprite0_next_ = false; // primary sprite 0 is among them
  bool sprite0_line_ = false; // ... and is among the current line's units
  struct SpriteUnit {
    u8 lo = 0, hi = 0, attr = 0, x = 0;
    bool active = false;      // slot holds a real sprite (not a dummy fetch)
  };
  std::array<SpriteUnit, 8> sprites_{};
  u16 sprite_addr_ = 0;  // pattern address of the sprite being fetched
  u8 sprite_lo_ = 0;

  std::vector<u32> framebuffer_ = std::vector<u32>(kWidth * kHeight, 0);

  // Beam
  s32 scanline_ = 0;
  s32 dot_ = 0;
  u64 frame_ = 0;
  u64 dot_clock_ = 0;  // dots since power-on; time base for the latch decay
};

}  // namespace emu::nes
