// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// WDC 65C816: the CPU core of the SNES's 5A22 (and later of the SA-1).
//
// Cycle accuracy: every cycle of every instruction is one call to the Bus:
// read() or write() for a cycle that drives the bus (VDA or VPA active),
// idle() for an internal operation. Timing therefore falls out of the access
// sequence, as in the NES core: the SNES bus charges each access by its
// address (6, 8 or 12 master clocks) and each idle cycle 6.
//
// Verified against Tom Harte's SingleStepTests (every opcode, native and
// emulation mode): registers, memory, and every bus cycle's address, value
// and kind. See snes/tests/w65816_test.cpp.
class W65816 {
 public:
  // The kind of a bus cycle: which of VDA/VPA (and VPB) the chip signals.
  enum class Cycle : u8 {
    Opcode,   // VDA + VPA: the first byte of an instruction
    Program,  // VPA: an operand byte
    Data,     // VDA: data, pointers, the stack
    Vector,   // VDA + VPB: an interrupt vector
  };

  class Bus {
   public:
    virtual ~Bus() = default;
    virtual u8 read(u32 addr, Cycle kind) = 0;  // addr: 24 bits
    virtual void write(u32 addr, u8 value) = 0;
    virtual void idle() = 0;  // an internal operation cycle
  };

  enum Flag : u8 {
    FlagC = 0x01, FlagZ = 0x02, FlagI = 0x04, FlagD = 0x08,
    FlagX = 0x10,  // 8-bit index registers (in emulation mode: always 1; B on the stack)
    FlagM = 0x20,  // 8-bit accumulator and memory (in emulation mode: always 1)
    FlagV = 0x40, FlagN = 0x80,
  };

  struct Registers {
    u16 a = 0, x = 0, y = 0;
    u16 s = 0x01FF;  // emulation mode: the high byte is always 1
    u16 d = 0;       // direct page
    u16 pc = 0;
    u8 dbr = 0;      // data bank
    u8 pbr = 0;      // program bank
    u8 p = FlagM | FlagX | FlagI;
    bool e = true;   // emulation mode
  };

  explicit W65816(Bus& bus) : bus_(bus) {}

  void reset();  // the /RES sequence: emulation mode, vector $FFFC
  void step();   // one instruction (MVN/MVP: one byte), interrupt, or waiting cycle

  // Interrupt inputs. NMI is an edge: nmi() latches it. IRQ is a level.
  void nmi() { nmi_pending_ = true; }
  void set_irq(bool level) { irq_line_ = level; }
  bool waiting() const { return waiting_; }  // in WAI
  bool stopped() const { return stopped_; }  // in STP (until reset)

  Registers& regs() { return r_; }
  const Registers& regs() const { return r_; }
  // Puts the registers in a consistent state after they were set directly
  // (emulation mode forces M, X and the stack page; 8-bit index registers
  // have no high byte).
  void normalize();

  void serialize(Archive& ar);

 private:
  // --- bus cycles; each also samples the interrupt lines (interrupts are
  // taken after an instruction if they were pending at its last cycle) ---
  void poll() { int_poll_ = nmi_pending_ || (irq_line_ && !(r_.p & FlagI)); }
  u8 read(u32 addr, Cycle kind = Cycle::Data) {
    poll();
    return bus_.read(addr & 0xFFFFFF, kind);
  }
  void write(u32 addr, u8 value) {
    poll();
    bus_.write(addr & 0xFFFFFF, value);
  }
  void idle() {
    poll();
    bus_.idle();
  }
  u8 fetch() { return read(u32(r_.pbr) << 16 | r_.pc++, Cycle::Program); }
  u16 fetch16() {
    const u8 lo = fetch();
    return u16(lo | fetch() << 8);
  }

  bool m8() const { return r_.e || (r_.p & FlagM); }
  bool x8() const { return r_.e || (r_.p & FlagX); }

  // --- the stack: push/pull wrap within page 1 in emulation mode; the
  // 65816's own instructions (PEA, PHD, JSL, ...) use all 16 bits of S and
  // only then put it back in page 1 ---
  void push(u8 v);
  u8 pull();
  void push_n(u8 v) { write(r_.s--, v); }
  u8 pull_n() { return read(++r_.s); }
  void stack_page() {
    if (r_.e) r_.s = u16(0x0100 | (r_.s & 0xFF));
  }

  // --- direct page: bank 0; in emulation mode with DL = 0 the 6502's
  // instructions wrap within the page ---
  u32 direct(u32 offset) const {
    if (r_.e && (r_.d & 0xFF) == 0) return r_.d | (offset & 0xFF);
    return u16(r_.d + offset);
  }
  u32 direct_n(u32 offset) const { return u16(r_.d + offset); }
  void idle_dl() {
    if (r_.d & 0xFF) idle();
  }

  // --- operands ---
  enum class Mode : u8 {
    DirXInd,      // (d,x)
    StackRel,     // d,s
    Dir,          // d
    DirIndLong,   // [d]
    Imm,          // #
    Abs,          // a
    AbsLong,      // al
    DirIndY,      // (d),y
    DirInd,       // (d)
    StackRelIndY, // (d,s),y
    DirX,         // d,x
    DirY,         // d,y
    DirIndLongY,  // [d],y
    AbsY,         // a,y
    AbsX,         // a,x
    AbsLongX,     // al,x
  };
  enum class Access : u8 { Read, Write, Modify };
  // An operand's address. Its bytes are at successive addresses, which wrap
  // differently by mode: 24 bits (data bank, long), bank 0 (stack relative),
  // or the direct page's rules.
  struct Ea {
    enum Kind : u8 { Long, Bank0, Direct } kind;
    u32 base;
  };
  u32 at(const Ea& ea, u32 i) const {
    switch (ea.kind) {
      case Ea::Long: return (ea.base + i) & 0xFFFFFF;
      case Ea::Bank0: return (ea.base + i) & 0xFFFF;
      case Ea::Direct: break;
    }
    return direct(ea.base + i);
  }
  Ea resolve(Mode mode, Access access);
  u16 load(const Ea& ea, bool wide);
  void store(const Ea& ea, u16 value, bool wide);
  u16 operand(Mode mode, bool wide);  // a read operand (immediate or memory)
  template <class F>
  void modify(Mode mode, F&& op);     // read-modify-write, width M

  // --- execution ---
  void execute(u8 opcode);
  void alu(u8 group, u16 value);  // ORA AND EOR ADC (STA) LDA CMP SBC
  void branch(bool taken);
  void interrupt(u16 native_vector, u16 emulation_vector, bool hardware);
  void block_move(int step);

  void set_nz8(u8 v) { r_.p = u8((r_.p & ~(FlagN | FlagZ)) | (v & 0x80) | (v == 0 ? FlagZ : 0)); }
  void set_nz16(u16 v) {
    r_.p = u8((r_.p & ~(FlagN | FlagZ)) | ((v >> 8) & 0x80) | (v == 0 ? FlagZ : 0));
  }
  void set_nz(u16 v, bool wide) { wide ? set_nz16(v) : set_nz8(u8(v)); }
  void set_flag(u8 flag, bool on) { r_.p = on ? u8(r_.p | flag) : u8(r_.p & ~flag); }
  void set_p(u8 value);  // PLP, RTI, REP, SEP: emulation mode and 8-bit index rules

  u16 adc(u16 a, u16 v, bool wide);
  u16 sbc(u16 a, u16 v, bool wide);
  void compare(u16 reg, u16 v, bool wide);

  Bus& bus_;
  Registers r_;
  bool nmi_pending_ = false;
  bool irq_line_ = false;
  bool int_poll_ = false;     // the interrupt lines as of the current cycle
  bool int_pending_ = false;  // ... as of the last instruction's last cycle
  bool waiting_ = false;
  bool stopped_ = false;
};

}  // namespace emu::snes
