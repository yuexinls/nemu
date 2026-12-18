// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include <vector>

#include "common/archive.h"
#include "common/console.h"
#include "nes/core/apu.h"
#include "nes/core/cartridge.h"
#include "nes/core/mapper.h"
#include "nes/core/ppu.h"

namespace emu::nes {

// The CPU's view of the machine: address decoding plus the clock. Every CPU
// cycle calls tick(), which advances the APU by one cycle and the PPU by
// three dots. That is what keeps the whole system cycle-accurate without a
// general scheduler.
class Bus {
 public:
  // External (non-APU) IRQ sources: mappers now, test code today. Level-triggered, wired-OR.
  enum IrqSource : u8 { IrqMapper = 1, IrqTest = 2 };

  void attach(Cartridge* cart) {
    cart_ = cart;
    mapper_ = cart ? &cart->mapper() : nullptr;
    ppu_.attach(mapper_);
    if (mapper_) mapper_->attach_clock(&cycles_);
  }
  void power_on();
  void reset();  // soft reset of the PPU/APU side

  u8 read(u16 addr);                // with side effects; updates open bus
  u8 read_controller(int port);
  void write(u16 addr, u8 value);
  u8 peek(u16 addr) const;          // no side effects (debugger / trace)

  // One CPU cycle is split around the bus access so that PPU/APU state seen by
  // the access, and the instant interrupt lines change, sit at a realistic
  // point inside the cycle. Reads and writes land at slightly different points
  // of the cycle (a write one PPU dot later), as in hardware. The CPU/PPU phase
  // is not documented anywhere; these two values are the only combination
  // (of 36 tried) under which all of blargg's ppu_vbl_nmi, vbl_nmi_timing and
  // cpu_interrupts_v2 ROMs pass. See NOTES.md before changing them.
  static constexpr int kPpuDotsBeforeRead = 2;
  static constexpr int kPpuDotsBeforeWrite = 3;
  void tick_begin(bool is_write) {
    ++cycles_;
    if (mapper_ && mapper_->wants_cpu_cycles()) mapper_->cpu_cycle();
    apu_.tick();
    dots_run_ = is_write ? kPpuDotsBeforeWrite : kPpuDotsBeforeRead;
    for (int i = 0; i < dots_run_; ++i) ppu_.tick();
  }
  void tick_end() {
    for (int i = dots_run_; i < 3; ++i) ppu_.tick();
  }
  u64 cycles() const { return cycles_; }

  // Lines into the CPU, sampled by it at the start of every cycle.
  bool nmi_line() const { return nmi_external_ || ppu_.nmi_line(); }
  bool irq_line() const {
    return irq_mask_ != 0 || apu_.frame_irq() || apu_.dmc_irq() || (mapper_ && mapper_->irq_line());
  }

  // Hooks for mappers and tests to drive the lines directly.
  void set_nmi_line(bool asserted) { nmi_external_ = asserted; }
  void set_irq_line(IrqSource source, bool asserted) {
    irq_mask_ = static_cast<u8>(asserted ? (irq_mask_ | source) : (irq_mask_ & ~source));
  }

  // $4014 write: the CPU performs the transfer (it owns the stall timing).
  bool dma_pending() const { return dma_pending_; }
  u8 take_dma_page() {
    dma_pending_ = false;
    return dma_page_;
  }

  // Standard controllers. Bit layout of `mask`, in the order the shift register
  // delivers them: 0=A 1=B 2=Select 3=Start 4=Up 5=Down 6=Left 7=Right.
  void set_buttons(int port, u32 mask) { buttons_[port & 1] = static_cast<u8>(mask); }

  u8* ram() { return ram_.data(); }  // the 2 KB of console RAM
  Ppu& ppu() { return ppu_; }
  const Ppu& ppu() const { return ppu_; }
  Apu& apu() { return apu_; }
  const Apu& apu() const { return apu_; }

  void serialize(Archive& ar);

  // Game Genie style cheats on cartridge reads ($4020-$FFFF); see Console::set_read_patches.
  void set_read_patches(std::vector<Console::ReadPatch> patches) { read_patches_ = std::move(patches); }

 private:
  std::vector<Console::ReadPatch> read_patches_;
  std::array<u8, 0x800> ram_{};
  u8 open_bus_ = 0;
  u64 cycles_ = 0;
  bool nmi_external_ = false;
  u8 irq_mask_ = 0;
  int dots_run_ = 0;  // PPU dots already run in the current CPU cycle
  bool dma_pending_ = false;
  u8 dma_page_ = 0;
  std::array<u8, 2> buttons_{};  // what the player is holding
  std::array<u8, 2> shift_{};    // the controllers' 4021 shift registers
  bool strobe_ = false;          // $4016 bit 0
  // Cycle of each port's last read, and whether its clock is still owed: the
  // shift register is clocked when the port's output enable is released, i.e.
  // at the end of a run of reads on consecutive cycles (DMA halt cycles
  // repeating a $4016 read count as one read).
  std::array<u64, 2> last_joy_read_{~u64{0} - 1, ~u64{0} - 1};
  std::array<bool, 2> joy_shift_pending_{};
  Ppu ppu_;
  Apu apu_;
  Cartridge* cart_ = nullptr;  // not owned
  Mapper* mapper_ = nullptr;   // cart_'s mapper, cached
};

}  // namespace emu::nes
