// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/apu.h"

#include <cstring>
#include <numeric>

namespace emu::snes {

namespace {

// The S-SMP's boot ROM ("IPL"), mapped at $FFC0-$FFFF while CONTROL bit 7 is
// set: clears $00-$EF, says $AA $BB on ports 0-1, then loads blocks the main
// CPU sends through the ports and jumps where it is told.
constexpr u8 kIplRom[64] = {
    0xCD, 0xEF, 0xBD, 0xE8, 0x00, 0xC6, 0x1D, 0xD0, 0xFC, 0x8F, 0xAA, 0xF4, 0x8F, 0xBB, 0xF5, 0x78,
    0xCC, 0xF4, 0xD0, 0xFB, 0x2F, 0x19, 0xEB, 0xF4, 0xD0, 0xFC, 0x7E, 0xF4, 0xD0, 0x0B, 0xE4, 0xF5,
    0xCB, 0xF4, 0xD7, 0x00, 0xFC, 0xD0, 0xF3, 0xAB, 0x01, 0x10, 0xEF, 0x7E, 0xF4, 0x10, 0xEB, 0xBA,
    0xF6, 0xDA, 0x00, 0xBA, 0xF4, 0xC4, 0xF4, 0xDD, 0x5D, 0xD0, 0xDB, 0x1F, 0x00, 0x00, 0xC0, 0xFF,
};

constexpr u64 kApuHz = 24606720;
// TEST bits 4-5 (RAM) / 6-7 (I/O, the ROM, internal cycles): wait states.
constexpr int kCycleClocks[4] = {24, 48, 120, 240};
constexpr int kTimerTicks[4] = {1, 2, 4, 8};  // (the timers do not slow down as much)
// The timers' stage 1 toggles every 64 (T0, T1) or 8 (T2) ticks of a cycle:
// counting falling edges, 8 kHz and 64 kHz at 1.024 MHz.
constexpr int kTimerPeriods[3] = {64, 64, 8};

}  // namespace

void Apu::power(Region region) {
  // Ticks: master clocks x ticks_per_master_ == APU clocks x ticks_per_apu_.
  // NTSC's master clock is 236250000/11 Hz exactly; PAL's 21281370 Hz.
  const u64 master_num = region == Region::Pal ? 21281370 : 236250000;
  const u64 master_den = region == Region::Pal ? 1 : 11;
  const u64 g = std::gcd(kApuHz * master_den, master_num);
  ticks_per_master_ = kApuHz * master_den / g;
  ticks_per_apu_ = master_num / g;
  ram_.fill(0);
  dsp_.power();
  dsp_clocks_ = 0;
  clock_ = ticks_ = 0;
  cpu_base_clock_ = cpu_base_ticks_ = 0;
  reset();
}

void Apu::reset() {
  test_ = 0x0A;
  ipl_enabled_ = true;
  aux_[0] = aux_[1] = 0;
  for (Timer& t : timers_) t = Timer{};
  dsp_addr_ = 0;
  dsp_.reset();
  in_.fill(0);
  out_.fill(0);
  for (auto& q : in_pending_) q.clear();
  for (auto& q : out_pending_) q.clear();
  core_.regs() = Spc700::Registers{};
  core_.reset();
}

// ---- time ------------------------------------------------------------------------

int Apu::cycle_clocks(u16 addr) const {
  const bool internal = (addr & 0xFFF0) == 0x00F0 || (addr >= 0xFFC0 && ipl_enabled_);
  return internal ? (test_ >> 6) & 3 : (test_ >> 4) & 3;
}

void Apu::tick(int wait) {
  clock_ += u64(kCycleClocks[wait]);
  ticks_ += u64(kCycleClocks[wait]) * ticks_per_apu_;
  for (dsp_clocks_ += kCycleClocks[wait]; dsp_clocks_ >= 24; dsp_clocks_ -= 24) dsp_.step();
  for (int i = 0; i < 3; ++i) timer_step(timers_[i], kTimerPeriods[i], kTimerTicks[wait]);
}

void Apu::timer_step(Timer& t, int period, int ticks) {
  t.stage0 += ticks;
  while (t.stage0 >= period) {
    t.stage0 -= period;
    t.stage1 = !t.stage1;
    timer_edge(t);
  }
}

// Stage 2 counts falling edges of stage 1 (gated by TEST); at the target, the
// 4-bit counter steps.
void Apu::timer_edge(Timer& t) {
  const bool level = t.stage1 && (test_ & 0x08) && !(test_ & 0x01);
  const bool fell = t.line && !level;
  t.line = level;
  if (!fell || !t.enable) return;
  if (++t.stage2 != t.target) return;  // (target 0: after 256)
  t.stage2 = 0;
  t.stage3 = (t.stage3 + 1) & 15;
}

// ---- the SPC700's bus ------------------------------------------------------------

u8 Apu::read(u16 addr) {
  tick(cycle_clocks(addr));
  if ((addr & 0xFFF0) == 0x00F0) return io_read(addr);
  if (addr >= 0xFFC0 && ipl_enabled_) return kIplRom[addr & 0x3F];
  return ram_[addr];
}

void Apu::write(u16 addr, u8 value) {
  tick(cycle_clocks(addr));
  if ((addr & 0xFFF0) == 0x00F0) io_write(addr, value);
  if (test_ & 0x02) ram_[addr] = value;  // (I/O writes land in RAM too)
}

void Apu::idle() { tick((test_ >> 6) & 3); }

u8 Apu::io_read(u16 addr) {
  switch (addr & 0x0F) {
    case 0x2: return dsp_addr_;
    case 0x3: return dsp_.read(dsp_addr_);
    case 0x4: case 0x5: case 0x6: case 0x7: {
      const int port = addr & 3;
      apply_in(port, ticks_);
      return in_[port];
    }
    case 0x8: return aux_[0];
    case 0x9: return aux_[1];
    case 0xD: case 0xE: case 0xF: {  // counters: reading clears
      Timer& t = timers_[(addr & 0xF) - 0xD];
      const u8 v = t.stage3;
      t.stage3 = 0;
      return v;
    }
    default: return 0x00;  // TEST, CONTROL, the targets: write-only
  }
}

void Apu::io_write(u16 addr, u8 value) {
  switch (addr & 0x0F) {
    case 0x0:  // TEST (only with P clear)
      if (core_.regs().psw & Spc700::FlagP) break;
      test_ = value;
      for (Timer& t : timers_) timer_edge(t);  // (the gate may have changed)
      break;
    case 0x1:  // CONTROL
      for (int port = 0; port < 4; ++port) {
        if (value & (port < 2 ? 0x10 : 0x20)) {
          apply_in(port, ticks_);
          in_[port] = 0;
        }
      }
      for (int i = 0; i < 3; ++i) {
        Timer& t = timers_[i];
        const bool on = value >> i & 1;
        if (on && !t.enable) t.stage2 = t.stage3 = 0;  // enabling resets the counts
        t.enable = on;
      }
      ipl_enabled_ = value & 0x80;
      break;
    case 0x2: dsp_addr_ = value; break;
    case 0x3:
      if (dsp_addr_ < 0x80) dsp_.write(dsp_addr_, value);  // ($80-$FF: read-only mirrors)
      break;
    case 0x4: case 0x5: case 0x6: case 0x7: out_pending_[addr & 3].push_back({ticks_, value}); break;
    case 0x8: aux_[0] = value; break;
    case 0x9: aux_[1] = value; break;
    case 0xA: case 0xB: case 0xC: timers_[(addr & 0xF) - 0xA].target = value; break;
    default: break;  // (counters: read-only)
  }
}

// ---- the ports ---------------------------------------------------------------------

void Apu::apply_in(int port, u64 until) {
  auto& q = in_pending_[port];
  while (!q.empty() && q.front().ticks <= until) {
    in_[port] = q.front().value;
    q.pop_front();
  }
}

void Apu::apply_out(int port, u64 until) {
  auto& q = out_pending_[port];
  while (!q.empty() && q.front().ticks <= until) {
    out_[port] = q.front().value;
    q.pop_front();
  }
}

void Apu::cpu_write(int port, u8 value, u64 cpu_clock) {
  in_pending_[port & 3].push_back({cpu_ticks(cpu_clock), value});
}

u8 Apu::cpu_read(int port, u64 cpu_clock) {
  catch_up(cpu_clock);
  apply_out(port & 3, cpu_ticks(cpu_clock));
  return out_[port & 3];
}

void Apu::catch_up(u64 cpu_clock) {
  const u64 target = cpu_ticks(cpu_clock);
  cpu_base_clock_ = cpu_clock;
  cpu_base_ticks_ = target;
  while (ticks_ < target) core_.step();
  // What each side can no longer miss, folded in (keeps the queues short).
  for (int port = 0; port < 4; ++port) {
    apply_in(port, ticks_);
    apply_out(port, target);
  }
  rebase();
}

// Keeps tick counts small: both sides' times move down together.
void Apu::rebase() {
  if (ticks_ < (u64(1) << 62)) return;
  const u64 k = std::min(ticks_, cpu_base_ticks_);
  ticks_ -= k;
  cpu_base_ticks_ -= k;
  for (auto& q : in_pending_)
    for (Timed& t : q) t.ticks -= k;
  for (auto& q : out_pending_)
    for (Timed& t : q) t.ticks -= k;
}

// .spc: a 256-byte header (registers at $25), 64 KiB of RAM, 128 DSP
// registers, then the 64 bytes of RAM under the boot ROM.
bool Apu::load_spc(const std::vector<u8>& file, std::string& error) {
  static constexpr char kSignature[] = "SNES-SPC700 Sound File Data";
  if (file.size() < 0x10180 || std::memcmp(file.data(), kSignature, sizeof kSignature - 1) != 0) {
    error = "Not an SPC file";
    return false;
  }
  power(Region::Ntsc);
  std::memcpy(ram_.data(), file.data() + 0x100, 0x10000);
  if (file.size() >= 0x10200) std::memcpy(ram_.data() + 0xFFC0, file.data() + 0x101C0, 0x40);
  dsp_.load_regs(file.data() + 0x10100);
  Spc700::Registers& r = core_.regs();
  r.pc = u16(file[0x25] | file[0x26] << 8);
  r.a = file[0x27];
  r.x = file[0x28];
  r.y = file[0x29];
  r.psw = file[0x2A];
  r.sp = file[0x2B];
  // The I/O registers, from their place in RAM.
  test_ = 0x0A;
  const u8 control = ram_[0xF1];
  ipl_enabled_ = control & 0x80;
  for (int i = 0; i < 3; ++i) {
    timers_[i].enable = control >> i & 1;
    timers_[i].target = ram_[0xFA + i];
    timers_[i].stage3 = ram_[0xFD + i] & 15;
  }
  dsp_addr_ = ram_[0xF2];
  for (int i = 0; i < 4; ++i) in_[i] = ram_[0xF4 + i];  // (what the music driver last heard from the CPU)
  aux_[0] = ram_[0xF8];
  aux_[1] = ram_[0xF9];
  // An enabled echo buffer holds whatever was there: clear it, as players do.
  if (!(dsp_.read(0x6C) & 0x20)) {
    const int start = dsp_.read(0x6D) * 0x100, size = (dsp_.read(0x7D) & 0x0F) * 0x800;
    for (int i = 0; i < size; ++i) ram_[(start + i) & 0xFFFF] = 0;
  }
  return true;
}

void Apu::serialize(Archive& ar) {
  core_.serialize(ar);
  ar.io(ram_);
  dsp_.serialize(ar);
  ar.io(dsp_addr_);
  ar.io(dsp_clocks_);
  ar.io(clock_);
  ar.io(ticks_);
  ar.io(ticks_per_apu_);
  ar.io(ticks_per_master_);
  ar.io(cpu_base_clock_);
  ar.io(cpu_base_ticks_);
  ar.io(test_);
  ar.io(ipl_enabled_);
  ar.io(aux_);
  ar.io(timers_);
  ar.io(in_);
  ar.io(out_);
  for (auto* queues : {&in_pending_, &out_pending_}) {
    for (auto& q : *queues) {
      u32 n = u32(q.size());
      ar.io(n);
      if (ar.loading()) q.resize(n);
      for (Timed& t : q) {
        ar.io(t.ticks);
        ar.io(t.value);
      }
    }
  }
}

}  // namespace emu::snes
