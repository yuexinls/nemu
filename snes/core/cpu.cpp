// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/cpu.h"

#include <algorithm>

#include "snes/core/ppu.h"
#include "snes/core/snes.h"

namespace emu::snes {

namespace {
constexpr u64 kNever = std::numeric_limits<u64>::max();
// Positions within a line, in master clocks. Sources: anomie's timing notes
// and fullsnes, as bsnes uses them (marked where unverified on hardware).
constexpr int kNmiH = 2;            // RDNMI rises / falls 2 clocks into the line
constexpr int kVirqH = 10;          // a V-only IRQ fires 10 clocks into line VTIME
constexpr int kHirqDelay = 10;      // an H IRQ fires 10 clocks after dot HTIME begins
constexpr int kHdmaInitH = 12;      // line 0
constexpr int kJoypadStartH = 130;  // line vdisp
constexpr int kRefreshH = 538;      // DRAM refresh: the CPU stops for 40 clocks (CPU rev. 2)
constexpr int kRefreshClocks = 40;
constexpr int kHdmaH = 1104;        // each visible line
constexpr int kHblankEndH = 2, kHblankStartH = 1096;  // HVBJOY's hblank bit
constexpr int kDmaOverhead = 8, kDmaChannelOverhead = 8;
constexpr int kHdmaOverhead = 18;  // (unverified: anomie's figure)
}  // namespace

void Cpu::power(Region region) {
  region_ = region;
  clock_ = 0;
  frames_ = 0;
  mdr_ = 0;
  for (Channel& c : ch_) c = Channel{};
  wrmpya_ = wrmpyb_ = 0xFF;
  wrdiva_ = 0xFFFF;
  wrdivb_ = 0xFF;
  reset();
}

void Cpu::reset() {
  h_ = v_ = 0;
  field_ = false;
  nmitimen_ = 0;
  wrio_ = 0xFF;
  htime_ = vtime_ = 0x1FF;
  hdmaen_ = 0;
  dma_enable_ = 0;
  fast_rom_ = false;
  rddiv_ = rdmpy_ = 0;
  joy_.fill(0);
  rdnmi_ = timeup_ = false;
  mul_steps_ = div_steps_ = 0;
  alu_shift_ = 0;
  dma_pending_ = hdma_pending_ = hdma_init_pending_ = dma_active_ = false;
  for (Channel& c : ch_) c.hdma_completed = c.hdma_do_transfer = false;
  joy_counter_ = 33;
  joy_next_ = kNever;
  joy_busy_until_ = 0;
  refresh_stall_ = 0;
  for (Pad& p : pads_) p.latch(false);
  core_.set_irq(cart_irq_);
  core_.reset();
}

// ---- timing ---------------------------------------------------------------------

int Cpu::line_length() const {
  if (region_ == Region::Ntsc && !ppu_.interlace() && field_ && v_ == 240) return 1360;
  if (region_ == Region::Pal && ppu_.interlace() && field_ && v_ == 311) return 1368;
  return 1364;
}

int Cpu::lines_per_frame() const {
  return (region_ == Region::Pal ? 312 : 262) + (ppu_.interlace() && !field_ ? 1 : 0);
}

int Cpu::hdot() const {
  // Dots 323 and 327 last 6 clocks (except on the short line).
  if (region_ == Region::Ntsc && !ppu_.interlace() && v_ == 240 && field_) return h_ >> 2;
  return (h_ - ((h_ > 1292) << 1) - ((h_ > 1310) << 1)) >> 2;
}

int Cpu::speed(u32 addr) const {
  if (addr & 0x408000) return (addr & 0x800000) && fast_rom_ ? 6 : 8;  // ROM areas (FastROM: banks $80+)
  if ((addr + 0x6000) & 0x4000) return 8;                              // $0000-$1FFF, $6000-$7FFF
  if ((addr - 0x4000) & 0x7E00) return 6;                              // $2000-$3FFF, $4200-$5FFF
  return 12;                                                           // $4000-$41FF: the old joypad ports
}

int Cpu::next_event_h() const {
  int next = line_length();
  auto consider = [&](int h) {
    if (h > h_ && h < next) next = h;
  };
  const int vdisp = ppu_.vdisp();
  if (v_ == vdisp || v_ == 0) consider(kNmiH);
  if (v_ == 0) consider(kHdmaInitH);
  if (v_ == vdisp) consider(kJoypadStartH);
  consider(kRefreshH);
  if (v_ < vdisp) consider(kHdmaH);
  if (nmitimen_ & 0x10) {  // H IRQ (on line VTIME only, if the V IRQ is on too)
    if (!(nmitimen_ & 0x20) || v_ == vtime_) consider(htime_ * 4 + kHirqDelay);
  } else if ((nmitimen_ & 0x20) && v_ == vtime_) {
    consider(kVirqH);
  }
  return next;
}

void Cpu::step(int clocks) {
  while (clocks > 0) {
    const int event_h = next_event_h();
    int until = event_h - h_;
    if (joy_next_ != kNever) until = std::min<int>(until, int(std::max<u64>(joy_next_, clock_) - clock_));
    if (clocks < until) {
      h_ += clocks;
      clock_ += u64(clocks);
      return;
    }
    h_ += until;
    clock_ += u64(until);
    clocks -= until;
    if (clock_ >= joy_next_) joypad_step();
    if (h_ == event_h) line_events();
    clocks += refresh_stall_;  // (DRAM refresh: time passes, the CPU waits)
    refresh_stall_ = 0;
  }
}

void Cpu::line_events() {
  const int vdisp = ppu_.vdisp();
  if (h_ == kNmiH) nmi_check();
  if (h_ == kHdmaInitH && v_ == 0) {
    for (Channel& c : ch_) c.hdma_completed = c.hdma_do_transfer = false;
    if (hdmaen_) hdma_pending_ = hdma_init_pending_ = true;
  }
  if (h_ == kJoypadStartH && v_ == vdisp && (nmitimen_ & 0x01)) {
    joy_counter_ = 0;
    joy_next_ = clock_;
    joy_busy_until_ = clock_ + 33 * 128;
    joypad_step();
  }
  if (h_ == kRefreshH) refresh_stall_ = kRefreshClocks;
  if (h_ == kHdmaH && v_ < vdisp) {
    for (int i = 0; i < 8; ++i)
      if ((hdmaen_ >> i & 1) && !ch_[i].hdma_completed) hdma_pending_ = true;
  }
  if (nmitimen_ & 0x10) {
    if ((!(nmitimen_ & 0x20) || v_ == vtime_) && h_ == htime_ * 4 + kHirqDelay) irq_fire();
  } else if ((nmitimen_ & 0x20) && v_ == vtime_ && h_ == kVirqH) {
    irq_fire();
  }
  if (h_ >= line_length()) end_of_line();
}

void Cpu::end_of_line() {
  snes_.line_end();  // (the APU catches up)
  h_ -= line_length();
  if (++v_ >= lines_per_frame()) {
    v_ = 0;
    field_ = !field_;
    ++frames_;
  }
}

void Cpu::nmi_check() {
  if (v_ == ppu_.vdisp()) {
    rdnmi_ = true;
    ppu_.vblank_start();
    if (nmitimen_ & 0x80) core_.nmi();
  } else if (v_ == 0) {
    rdnmi_ = false;
  }
}

void Cpu::irq_fire() {
  timeup_ = true;
  core_.set_irq(true);
}

void Cpu::set_cart_irq(bool level) {
  cart_irq_ = level;
  core_.set_irq(timeup_ || cart_irq_);
}

// Auto-joypad: latch, then 16 bits from each port into JOY1-4, a bit per 256 clocks.
void Cpu::joypad_step() {
  if (joy_counter_ >= 33) {
    joy_next_ = kNever;
    return;
  }
  if (joy_counter_ == 0) {
    for (Pad& p : pads_) p.latch(true);
  } else if (joy_counter_ == 1) {
    for (Pad& p : pads_) p.latch(false);
    joy_.fill(0);
  } else if (!(joy_counter_ & 1)) {
    joy_[0] = u16(joy_[0] << 1 | pads_[0].data());
    joy_[1] = u16(joy_[1] << 1 | pads_[1].data());
    joy_[2] = u16(joy_[2] << 1);  // (no multitap: the second data lines read 0)
    joy_[3] = u16(joy_[3] << 1);
  }
  ++joy_counter_;
  joy_next_ = joy_counter_ < 33 ? joy_next_ + 128 : kNever;
}

// ---- the CPU's bus ---------------------------------------------------------------

u8 Cpu::read(u32 addr, W65816::Cycle) {
  const int s = speed(addr);
  dma_edge(s);
  step(s - 4);
  mdr_ = snes_.read_a(addr, mdr_);
  step(4);
  alu_edge();
  return mdr_;
}

void Cpu::write(u32 addr, u8 value) {
  const int s = speed(addr);
  dma_edge(s);
  step(s);
  mdr_ = value;
  snes_.write_a(addr, value);
  alu_edge();
}

void Cpu::idle() {
  dma_edge(6);
  step(6);
  alu_edge();
}

// The multiply/divide unit: one step of shift-and-add (8 for a product) or
// shift-and-subtract (16 for a quotient) per CPU cycle, so reading early
// gives a partial result, as on hardware.
void Cpu::alu_edge() {
  if (mul_steps_) {
    --mul_steps_;
    if (rddiv_ & 1) rdmpy_ = u16(rdmpy_ + alu_shift_);
    rddiv_ >>= 1;
    alu_shift_ <<= 1;
  }
  if (div_steps_) {
    --div_steps_;
    rddiv_ = u16(rddiv_ << 1);
    alu_shift_ >>= 1;
    if (rdmpy_ >= alu_shift_) {
      rdmpy_ = u16(rdmpy_ - alu_shift_);
      rddiv_ |= 1;
    }
  }
}

// ---- I/O registers ----------------------------------------------------------------

u8 Cpu::io_read(u16 addr) {
  if (addr >= 0x4300) {
    const Channel& c = ch_[(addr >> 4) & 7];
    switch (addr & 0xF) {
      case 0x0: return c.params;
      case 0x1: return c.bbad;
      case 0x2: return u8(c.a1);
      case 0x3: return u8(c.a1 >> 8);
      case 0x4: return c.a1b;
      case 0x5: return u8(c.das);
      case 0x6: return u8(c.das >> 8);
      case 0x7: return c.dasb;
      case 0x8: return u8(c.a2);
      case 0x9: return u8(c.a2 >> 8);
      case 0xA: return c.nltr;
      case 0xB: case 0xF: return c.unused;
      default: return mdr_;
    }
  }
  switch (addr) {
    case 0x4016: return u8((mdr_ & 0xFC) | pads_[0].data());
    case 0x4017: return u8((mdr_ & 0xE0) | 0x1C | pads_[1].data());
    case 0x4210: {  // RDNMI: the vblank flag (cleared by reading), CPU version 2
      const u8 v = u8((mdr_ & 0x70) | (rdnmi_ ? 0x80 : 0) | 0x02);
      rdnmi_ = false;
      return v;
    }
    case 0x4211: {  // TIMEUP: the IRQ flag (reading acknowledges the IRQ)
      const u8 v = u8((mdr_ & 0x7F) | (timeup_ ? 0x80 : 0));
      timeup_ = false;
      core_.set_irq(cart_irq_);
      return v;
    }
    case 0x4212: {  // HVBJOY
      const bool vblank = v_ >= ppu_.vdisp();
      const bool hblank = h_ <= kHblankEndH || h_ >= kHblankStartH;
      return u8((mdr_ & 0x3E) | (vblank ? 0x80 : 0) | (hblank ? 0x40 : 0) | (clock_ < joy_busy_until_ ? 1 : 0));
    }
    case 0x4213: return wrio_;  // RDIO: the I/O port (nothing drives it: what WRIO set)
    case 0x4214: return u8(rddiv_);
    case 0x4215: return u8(rddiv_ >> 8);
    case 0x4216: return u8(rdmpy_);
    case 0x4217: return u8(rdmpy_ >> 8);
    case 0x4218: case 0x421A: case 0x421C: case 0x421E: return u8(joy_[(addr - 0x4218) >> 1]);
    case 0x4219: case 0x421B: case 0x421D: case 0x421F: return u8(joy_[(addr - 0x4218) >> 1] >> 8);
    default: return mdr_;  // write-only registers
  }
}

void Cpu::io_write(u16 addr, u8 data) {
  if (addr >= 0x4300) {
    Channel& c = ch_[(addr >> 4) & 7];
    switch (addr & 0xF) {
      case 0x0: c.params = data; break;
      case 0x1: c.bbad = data; break;
      case 0x2: c.a1 = u16((c.a1 & 0xFF00) | data); break;
      case 0x3: c.a1 = u16((c.a1 & 0x00FF) | data << 8); break;
      case 0x4: c.a1b = data; break;
      case 0x5: c.das = u16((c.das & 0xFF00) | data); break;
      case 0x6: c.das = u16((c.das & 0x00FF) | data << 8); break;
      case 0x7: c.dasb = data; break;
      case 0x8: c.a2 = u16((c.a2 & 0xFF00) | data); break;
      case 0x9: c.a2 = u16((c.a2 & 0x00FF) | data << 8); break;
      case 0xA: c.nltr = data; break;
      case 0xB: case 0xF: c.unused = data; break;
      default: break;
    }
    return;
  }
  switch (addr) {
    case 0x4016:
      for (Pad& p : pads_) p.latch(data & 1);
      break;
    case 0x4200: {  // NMITIMEN
      const bool nmi_was_on = nmitimen_ & 0x80;
      nmitimen_ = data;
      if (!nmi_was_on && (data & 0x80) && rdnmi_) core_.nmi();  // enabled during vblank: NMI now
      if (!(data & 0x30)) {
        timeup_ = false;
        core_.set_irq(cart_irq_);
      }
      break;
    }
    case 0x4201:  // WRIO: bit 7 going low latches the H/V counters
      if ((wrio_ & 0x80) && !(data & 0x80)) ppu_.latch_counters();
      wrio_ = data;
      break;
    case 0x4202: wrmpya_ = data; break;
    case 0x4203:  // WRMPYB: starts a product (ignored while the unit is busy)
      rdmpy_ = 0;
      if (mul_steps_ || div_steps_) break;
      wrmpyb_ = data;
      rddiv_ = u16(wrmpyb_ << 8 | wrmpya_);
      mul_steps_ = 8;
      alu_shift_ = wrmpyb_;
      break;
    case 0x4204: wrdiva_ = u16((wrdiva_ & 0xFF00) | data); break;
    case 0x4205: wrdiva_ = u16((wrdiva_ & 0x00FF) | data << 8); break;
    case 0x4206:  // WRDIVB: starts a quotient
      rdmpy_ = wrdiva_;
      if (mul_steps_ || div_steps_) break;
      wrdivb_ = data;
      div_steps_ = 16;
      alu_shift_ = u32(wrdivb_) << 16;
      break;
    case 0x4207: htime_ = u16((htime_ & 0x100) | data); break;
    case 0x4208: htime_ = u16((htime_ & 0x0FF) | (data & 1) << 8); break;
    case 0x4209: vtime_ = u16((vtime_ & 0x100) | data); break;
    case 0x420A: vtime_ = u16((vtime_ & 0x0FF) | (data & 1) << 8); break;
    case 0x420B:  // MDMAEN
      dma_enable_ = data;
      if (data) dma_pending_ = true;
      break;
    case 0x420C: hdmaen_ = data; break;
    case 0x420D: fast_rom_ = data & 1; break;
    default: break;
  }
}

// ---- DMA and HDMA ------------------------------------------------------------------

// Called at the start of every CPU cycle. A transfer flagged during a cycle
// starts after the next one; it runs on the 8-clock DMA grid, and the CPU
// then waits to fall back in step with its own cycle length.
void Cpu::dma_edge(int speed) {
  if (!dma_active_) {
    if (dma_pending_ || hdma_pending_) dma_active_ = true;
    return;
  }
  const u64 start = clock_;
  step(int((8 - clock_ % 8) % 8));
  if (hdma_pending_) {
    hdma_pending_ = false;
    if (hdma_init_pending_) {
      hdma_init_pending_ = false;
      hdma_init();
    } else {
      hdma_run();
    }
  }
  if (dma_pending_) {
    dma_pending_ = false;
    if (dma_enable_) dma_run();
  }
  dma_active_ = false;
  const int spent = int((clock_ - start) % u64(speed));
  if (spent) step(speed - spent);
}

bool Cpu::dma_a_valid(u32 addr) const {
  // The A bus cannot reach the B bus or the CPU's own registers.
  if ((addr & 0x40FF00) == 0x2100) return false;
  if ((addr & 0x40FE00) == 0x4000) return false;
  if ((addr & 0x40FFE0) == 0x4200) return false;
  if ((addr & 0x40FF80) == 0x4300) return false;
  return true;
}

u8 Cpu::dma_read_a(u32 addr) {
  step(8);
  return mdr_ = dma_a_valid(addr) ? snes_.read_a(addr, mdr_) : mdr_;
}

void Cpu::dma_transfer(Channel& c, u32 a, u8 index) {
  static constexpr u8 kPattern[8][4] = {{0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
                                        {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}};
  const u8 b = u8(c.bbad + kPattern[c.params & 7][index & 3]);
  // WRAM to/from WMDATA cannot work: both sides are the same RAM.
  const bool wram_loop = b == 0x80 && Snes::is_wram(a);
  step(4);
  if (!(c.params & 0x80)) {  // A to B
    mdr_ = dma_a_valid(a) ? snes_.read_a(a, mdr_) : mdr_;
    step(4);
    if (!wram_loop) snes_.write_b(b, mdr_);
  } else {  // B to A
    mdr_ = wram_loop ? mdr_ : snes_.read_b(b, mdr_);
    step(4);
    if (dma_a_valid(a)) snes_.write_a(a, mdr_);
  }
}

void Cpu::dma_run() {
  step(kDmaOverhead);
  for (int i = 0; i < 8; ++i) {
    if (!(dma_enable_ >> i & 1)) continue;
    Channel& c = ch_[i];
    step(kDmaChannelOverhead);
    u8 index = 0;
    do {
      dma_transfer(c, u32(c.a1b) << 16 | c.a1, index++);
      if (!(c.params & 0x08)) c.a1 = (c.params & 0x10) ? u16(c.a1 - 1) : u16(c.a1 + 1);
      --c.das;
      if (hdma_pending_) {  // HDMA takes over between two bytes
        hdma_pending_ = false;
        if (hdma_init_pending_) {
          hdma_init_pending_ = false;
          hdma_init();
        } else {
          hdma_run();
        }
      }
    } while (c.das != 0 && (dma_enable_ >> i & 1));
    dma_enable_ &= u8(~(1 << i));
  }
}

void Cpu::hdma_init() {
  step(kHdmaOverhead);
  for (int i = 0; i < 8; ++i) {
    if (!(hdmaen_ >> i & 1)) continue;
    Channel& c = ch_[i];
    dma_enable_ &= u8(~(1 << i));  // HDMA stops a DMA on its channel
    c.a2 = c.a1;
    c.nltr = 0;
    c.hdma_do_transfer = true;
    // Load the first line counter (and indirect address).
    const u8 data = dma_read_a(u32(c.a1b) << 16 | c.a2);
    c.nltr = data;
    ++c.a2;
    c.hdma_completed = data == 0;
    c.hdma_do_transfer = !c.hdma_completed;
    if (c.params & 0x40) {
      const u8 lo = dma_read_a(u32(c.a1b) << 16 | c.a2++);
      const u8 hi = dma_read_a(u32(c.a1b) << 16 | c.a2++);
      c.das = u16(lo | hi << 8);
    }
  }
}

void Cpu::hdma_run() {
  step(kHdmaOverhead);
  static constexpr int kLength[8] = {1, 2, 2, 4, 4, 4, 2, 4};
  auto active = [this](int i) { return (hdmaen_ >> i & 1) && !ch_[i].hdma_completed; };
  for (int i = 0; i < 8; ++i) {
    if (!active(i)) continue;
    Channel& c = ch_[i];
    dma_enable_ &= u8(~(1 << i));
    if (!c.hdma_do_transfer) continue;
    for (int k = 0; k < kLength[c.params & 7]; ++k) {
      const u32 a = (c.params & 0x40) ? u32(c.dasb) << 16 | c.das++ : u32(c.a1b) << 16 | c.a2++;
      dma_transfer(c, a, u8(k));
    }
  }
  for (int i = 0; i < 8; ++i) {
    if (!active(i)) continue;
    Channel& c = ch_[i];
    --c.nltr;
    c.hdma_do_transfer = c.nltr & 0x80;
    // Each active channel reads its table every line (the line's per-channel cost).
    const u8 data = dma_read_a(u32(c.a1b) << 16 | c.a2);
    if ((c.nltr & 0x7F) != 0) continue;
    c.nltr = data;
    ++c.a2;
    c.hdma_completed = data == 0;
    c.hdma_do_transfer = !c.hdma_completed;
    if (c.params & 0x40) {
      // A channel that ends reads one byte of indirect address, or none more
      // when no later channel is still active (the hardware stops early).
      bool later = false;
      for (int j = i + 1; j < 8; ++j) later |= active(j);
      const u8 hi1 = dma_read_a(u32(c.a1b) << 16 | c.a2++);
      c.das = u16(hi1 << 8);
      if (c.hdma_completed && !later) continue;
      const u8 hi2 = dma_read_a(u32(c.a1b) << 16 | c.a2++);
      c.das = u16(hi2 << 8 | c.das >> 8);
    }
  }
}

void Cpu::serialize(Archive& ar) {
  core_.serialize(ar);
  ar.io(region_);
  ar.io(clock_);
  ar.io(h_);
  ar.io(v_);
  ar.io(field_);
  ar.io(frames_);
  ar.io(mdr_);
  ar.io(nmitimen_);
  ar.io(wrio_);
  ar.io(wrmpya_);
  ar.io(wrmpyb_);
  ar.io(wrdiva_);
  ar.io(wrdivb_);
  ar.io(htime_);
  ar.io(vtime_);
  ar.io(hdmaen_);
  ar.io(dma_enable_);
  ar.io(fast_rom_);
  ar.io(rddiv_);
  ar.io(rdmpy_);
  ar.io(joy_);
  ar.io(rdnmi_);
  ar.io(timeup_);
  ar.io(cart_irq_);
  ar.io(mul_steps_);
  ar.io(div_steps_);
  ar.io(alu_shift_);
  ar.io(ch_);
  ar.io(dma_pending_);
  ar.io(hdma_pending_);
  ar.io(hdma_init_pending_);
  ar.io(dma_active_);
  ar.io(joy_counter_);
  ar.io(joy_next_);
  ar.io(joy_busy_until_);
  ar.io(pads_);
  ar.io(refresh_stall_);
}

}  // namespace emu::snes
