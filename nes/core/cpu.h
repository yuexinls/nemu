// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/archive.h"
#include "nes/core/instructions.h"

namespace emu::nes {

class Bus;

// MOS 6502 core of the Ricoh 2A03 (no decimal mode).
//
// Cycle accuracy: every cycle of every instruction is a bus access (including
// the dummy reads and writes real hardware performs) and each one calls
// Bus::tick(). Instruction timing therefore falls out of the access sequence
// rather than from a lookup table, and side-effecting registers see exactly
// the accesses they would on hardware.
class Cpu {
 public:
  enum Flag : u8 {
    FlagC = 0x01, FlagZ = 0x02, FlagI = 0x04, FlagD = 0x08,
    FlagB = 0x10,  // exists only on the stack, never in the register
    FlagU = 0x20,  // always reads as 1
    FlagV = 0x40, FlagN = 0x80,
  };

  struct Registers {
    u16 pc = 0;
    u8 a = 0, x = 0, y = 0;
    u8 sp = 0;
    u8 p = FlagU | FlagI;
    u8 pad = 0;  // (no padding in a save state: see Archive::io)
  };

  explicit Cpu(Bus& bus) : bus_(bus) {}

  void power_on();  // power-up register state, then the reset sequence
  void reset();     // the reset button: 7 cycles, SP -= 3, I set
  void step();      // one whole instruction, or one interrupt sequence

  Registers& regs() { return r_; }
  const Registers& regs() const { return r_; }
  bool jammed() const { return jammed_; }  // executed a KIL opcode

  void serialize(Archive& ar);

 private:
  enum class Access { Read, Write, Rmw };

  // --- bus access: one call == one CPU cycle ---
  void begin_cycle(bool is_write);  // capture the interrupt poll, start the bus cycle
  void end_cycle();    // finish the bus cycle, sample the NMI edge
  void tick() { begin_cycle(false); end_cycle(); }
  u8 read(u16 addr);
  void write(u16 addr, u8 value);
  void push(u8 value) { write(static_cast<u16>(0x100 | r_.sp--), value); }
  u8 pull() { return read(static_cast<u16>(0x100 | ++r_.sp)); }

  // --- execution ---
  void execute(u8 opcode);
  u16 resolve(Mode mode, Access access);
  u16 finish_indexed(u16 base, u8 index, Access access);
  void branch(bool taken);
  void apply_read(Op op, u8 value);
  u8 rmw_op(Op op, u8 value);
  void implied_op(Op op);
  void store_unstable(Op op, u16 addr);

  // --- the 2A03's DMA unit: OAM DMA ($4014) and DMC sample fetches ---
  // Both halt the CPU on its next read cycle; see run_dma().
  bool dma_wanted() const;
  void run_dma(u16 halted_addr);
  bool in_dma_ = false;

  // --- interrupts ---
  void reset_sequence();
  void hardware_interrupt();
  void interrupt_tail(bool brk);

  // --- ALU helpers ---
  void set_flag(Flag f, bool on) { r_.p = static_cast<u8>(on ? (r_.p | f) : (r_.p & ~f)); }
  bool flag(Flag f) const { return (r_.p & f) != 0; }
  void set_nz(u8 v);
  void adc(u8 v);
  void sbc(u8 v) { adc(static_cast<u8>(~v)); }
  void cmp(u8 reg, u8 v);
  u8 asl(u8 v);
  u8 lsr(u8 v);
  u8 rol(u8 v);
  u8 ror(u8 v);

  Bus& bus_;
  Registers r_;
  bool jammed_ = false;

  // Interrupt state. The poll that decides whether an interrupt follows an
  // instruction happens at the end of its second-to-last cycle. We capture the
  // inputs at the start of every cycle, so after the last cycle the captured
  // values are exactly those.
  bool nmi_prev_ = false;        // previous level of the NMI line (edge detect)
  bool nmi_latched_ = false;     // NMI edge seen, not yet serviced
  bool poll_nmi_ = false;
  bool poll_irq_ = false;        // IRQ asserted AND I flag clear, at poll time
  bool interrupt_pending_ = false;

  // Operand info left behind by finish_indexed() for the unstable stores.
  u8 last_base_hi_ = 0;
  bool last_crossed_ = false;
};

}  // namespace emu::nes
