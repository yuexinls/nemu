#pragma once
#include <array>

#include "common/archive.h"
#include "nes/core/apu.h"
#include "nes/core/cartridge.h"
#include "nes/core/mapper.h"
#include "nes/core/ppu.h"

#ifndef NEMU_PPU_DOTS_BEFORE
#define NEMU_PPU_DOTS_BEFORE 2  // calibrated: only 2 passes both blargg NMI tests
#endif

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
    ppu_.attach(cart ? &cart->mapper() : nullptr);
  }
  void power_on();
  void reset();  // soft reset of the PPU/APU side

  u8 read(u16 addr);                // with side effects; updates open bus
  void write(u16 addr, u8 value);
  u8 peek(u16 addr) const;          // no side effects (debugger / trace)

  // One CPU cycle is split around the bus access so that PPU/APU state seen by
  // the access, and the instant interrupt lines change, sit at a realistic
  // point inside the cycle. kPpuDotsBeforeAccess is a calibrated constant (the
  // CPU/PPU phase is not specified anywhere; see NOTES.md).
  static constexpr int kPpuDotsBeforeAccess = NEMU_PPU_DOTS_BEFORE;
  void tick_begin() {
    ++cycles_;
    apu_.tick();
    for (int i = 0; i < kPpuDotsBeforeAccess; ++i) ppu_.tick();
  }
  void tick_end() {
    for (int i = kPpuDotsBeforeAccess; i < 3; ++i) ppu_.tick();
  }
  u64 cycles() const { return cycles_; }

  // Lines into the CPU, sampled by it at the start of every cycle.
  bool nmi_line() const { return nmi_external_ || ppu_.nmi_line(); }
  bool irq_line() const { return irq_mask_ != 0 || apu_.frame_irq() || apu_.dmc_irq(); }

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

  void set_buttons(int port, u32 mask) { buttons_[port & 1] = static_cast<u8>(mask); }

  Ppu& ppu() { return ppu_; }
  const Ppu& ppu() const { return ppu_; }
  Apu& apu() { return apu_; }
  const Apu& apu() const { return apu_; }

  void serialize(Archive& ar);

 private:
  std::array<u8, 0x800> ram_{};
  u8 open_bus_ = 0;
  u64 cycles_ = 0;
  bool nmi_external_ = false;
  u8 irq_mask_ = 0;
  bool dma_pending_ = false;
  u8 dma_page_ = 0;
  std::array<u8, 2> buttons_{};
  Ppu ppu_;
  Apu apu_;
  Cartridge* cart_ = nullptr;  // not owned
};

}  // namespace emu::nes
