// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

class Cpu;

// The two PPU chips (5C77 + 5C78): registers $2100-$213F, VRAM, CGRAM and OAM
// with their ports and latches, the H/V counter latches, the Mode 7
// multiplier, the open-bus behaviour of both chips (ppu.cpp), and the picture
// (ppu_render.cpp).
//
// The picture is drawn a line at a time, with catch-up: a line is finished
// when the CPU's timing reaches its end, and any register change in the
// middle of a line first draws the pixels before it with the old values. So
// effects timed by the CPU or HDMA within a line land where they should, at
// the cost of a scanline renderer (sprites are fetched once per line, and the
// PPU's own fetch pipeline is not modelled).
//
// Output: 0x00RRGGBB, 256 or 512 pixels wide (512 when a line of the frame
// uses Mode 5/6 or pseudo-hires: 256-pixel lines are then doubled), 224 or
// 239 lines (overscan), twice that with interlace (the two fields woven).
class Ppu {
 public:
  void attach(const Cpu& cpu) { cpu_ = &cpu; }  // (the CPU's timing; set once by Snes)

  void power();
  void reset();

  u8 read(u8 reg, u8 cpu_mdr);  // reg: $00-$3F of $21xx
  void write(u8 reg, u8 data);

  // From the CPU's timing.
  void vblank_start();     // OAM address reload (when not in forced blank)
  void latch_counters();   // $2137 read, or WRIO bit 7 going low

  bool forced_blank() const { return inidisp_ & 0x80; }
  bool interlace() const { return setini_ & 0x01; }
  bool overscan() const { return setini_ & 0x04; }
  int vdisp() const { return overscan() ? 240 : 225; }  // the first line of vblank

  // State for tests and (later) the renderer.
  const std::array<u16, 0x8000>& vram() const { return vram_; }
  const std::array<u16, 256>& cgram() const { return cgram_; }
  const std::array<u8, 544>& oam() const { return oam_; }
  u8 reg(u8 r) const { return regs_[r & 0x3F]; }  // the last value written to $21rr
  u16 bg_hofs(int bg) const { return bg_hofs_[bg & 3]; }
  u16 bg_vofs(int bg) const { return bg_vofs_[bg & 3]; }

  // ---- picture (ppu_render.cpp) ----
  void catch_up();          // draw the current line up to the beam (before a change)
  void end_line(int v);     // from the CPU's timing, as line v ends
  const u32* frame() const { return out_; }  // the last complete frame
  int frame_width() const { return out_width_; }
  int frame_height() const { return out_height_; }
  int frame_lines() const { return out_lines_; }  // 224 or 239: the display height
  u64 frames_drawn() const { return frames_drawn_; }

  void serialize(Archive& ar);

 private:
  // ---- picture ----
  struct Line {  // the current line's layers
    std::array<std::array<u16, 512>, 4> bg_color{};  // 15-bit colour (512: Mode 5/6, else 256)
    std::array<std::array<u8, 512>, 4> bg_z{};       // depth (higher in front); 0 transparent
    std::array<std::array<u8, 512>, 4> bg_cg{};      // CGRAM index the colour came from (direct: 0)
    std::array<u8, 256> obj_index{};  // CGRAM index (0: none)
    std::array<u8, 256> obj_prio{};
  };
  void begin_line(int v);
  void draw(int x0, int x1);
  void draw_bg(int bg, int x0, int x1);
  void draw_mode7(int bg, int x0, int x1);
  void eval_sprites(int v);
  void compose(int x0, int x1);
  void finish_frame();
  int beam_x() const;
  // While the PPU draws, it owns CGRAM's and OAM's address lines: the CPU's
  // accesses go to whatever the PPU is reading at that moment.
  bool drawing_cgram() const;  // visible line, display on, H 88-1095
  bool drawing_oam() const;    // display on, V before vblank (evaluation runs all line)
  u16 oam_beam_address() const;

  std::vector<u32> fb_ = std::vector<u32>(512 * 478, 0);   // 512 wide always
  std::vector<u32> out256_ = std::vector<u32>(256 * 478, 0);
  const u32* out_ = nullptr;
  int out_width_ = 256, out_height_ = 224, out_lines_ = 224;
  u64 frames_drawn_ = 0;
  int line_ = -1;           // the visible line being drawn (-1: none)
  int line_x_ = 0;          // pixels of it done
  bool line_hires_ = false, line_bg_hires_ = false;
  bool frame_hires_ = false, frame_interlace_ = false, frame_overscan_ = false;
  int mosaic_y_ = 1, mosaic_count_ = 0;
  bool time_over_ = false, range_over_ = false;  // STAT77 bits 7 and 6
  u16 fixed_color_ = 0;     // COLDATA
  u8 cg_beam_ = 0;          // the CGRAM index of the last pixel drawn
  int display_on_line_ = -1;  // the line (and H) on which INIDISP last ended a forced blank
  int display_on_h_ = 0;
  Line ln_;
  u16 vram_address() const;  // with VMAIN's remapping
  bool vram_writable() const;

  const Cpu* cpu_ = nullptr;
  std::array<u16, 0x8000> vram_{};
  std::array<u16, 256> cgram_{};
  std::array<u8, 544> oam_{};
  std::array<u8, 0x40> regs_{};

  u8 inidisp_ = 0x80, setini_ = 0;
  u8 ppu1_mdr_ = 0, ppu2_mdr_ = 0;  // each chip's last value on its data lines

  // VRAM port
  u8 vmain_ = 0;
  u16 vaddr_ = 0;
  u16 vram_latch_ = 0;  // the read prefetch
  // CGRAM port
  u8 cgaddr_ = 0;
  bool cg_high_ = false;  // next access is the high byte
  u8 cg_latch_ = 0;
  // OAM port
  u16 oam_reload_ = 0;  // OAMADD (word address, + priority rotation bit 15)
  u16 oam_addr_ = 0;    // byte address 0-1023 (544 bytes, mirrored)
  u8 oam_latch_ = 0;
  // Scroll and Mode 7 latches
  u16 bg_hofs_[4] = {}, bg_vofs_[4] = {};
  u16 m7_hofs_ = 0, m7_vofs_ = 0;
  u8 bgofs_latch1_ = 0, bgofs_latch2_ = 0, m7_latch_ = 0;
  s16 m7_[6] = {};  // M7A, M7B, M7C, M7D, M7X, M7Y
  // Counter latches
  u16 hcounter_latch_ = 0, vcounter_latch_ = 0;
  bool hlatch_high_ = false, vlatch_high_ = false;
  bool counters_latched_ = false;  // STAT78 bit 6
};

}  // namespace emu::snes
