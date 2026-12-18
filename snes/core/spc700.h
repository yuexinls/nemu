// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// Sony SPC700: the CPU of the SNES's sound unit (the S-SMP).
//
// Cycle accuracy, as the W65816: every cycle is one call to the Bus, read(),
// write() or idle(). The dummy reads the chip makes (the byte after an
// opcode, a destination before it is written) are real reads at real
// addresses, because on the S-SMP some reads have effects (reading a timer
// counter clears it). Verified against SingleStepTests' spc700 suite: every
// register, the memory, every cycle's kind, address and value.
class Spc700 {
 public:
  class Bus {
   public:
    virtual ~Bus() = default;
    virtual u8 read(u16 addr) = 0;
    virtual void write(u16 addr, u8 value) = 0;
    virtual void idle() = 0;
  };

  enum Flag : u8 {
    FlagC = 0x01, FlagZ = 0x02, FlagI = 0x04, FlagH = 0x08,
    FlagB = 0x10, FlagP = 0x20,  // P: the direct page is $01xx
    FlagV = 0x40, FlagN = 0x80,
  };

  struct Registers {
    u16 pc = 0;
    u8 a = 0, x = 0, y = 0;
    u8 sp = 0xEF;
    u8 psw = 0x02;
  };

  explicit Spc700(Bus& bus) : bus_(bus) {}

  void reset();  // PC from the reset vector ($FFFE)
  void step();   // one instruction (SLEEP/STOP: two idle cycles)

  bool halted() const { return halted_; }  // after SLEEP or STOP (until reset)
  Registers& regs() { return r_; }
  const Registers& regs() const { return r_; }

  void serialize(Archive& ar);

 private:
  u8 read(u16 addr) { return bus_.read(addr); }
  void write(u16 addr, u8 v) { bus_.write(addr, v); }
  void idle() { bus_.idle(); }
  u8 fetch() { return read(r_.pc++); }
  u16 fetch16() {
    const u8 lo = fetch();
    return u16(lo | fetch() << 8);
  }
  void dummy_pc() { read(r_.pc); }  // (the byte after the opcode, read and discarded)
  u16 dp(u8 offset) const { return u16(((r_.psw & FlagP) ? 0x100 : 0) | offset); }
  void push(u8 v) { write(u16(0x100 | r_.sp--), v); }
  u8 pull() { return read(u16(0x100 | ++r_.sp)); }

  void set_nz(u8 v) { r_.psw = u8((r_.psw & ~(FlagN | FlagZ)) | (v & 0x80) | (v == 0 ? FlagZ : 0)); }
  void set_flag(u8 f, bool on) { r_.psw = on ? u8(r_.psw | f) : u8(r_.psw & ~f); }

  u8 alu(int op, u8 a, u8 b);  // 0 OR, 1 AND, 2 EOR, 3 CMP, 4 ADC, 5 SBC
  u8 adc(u8 a, u8 b);
  void branch(bool taken);     // reads the offset; 2 idle cycles when taken

  void execute(u8 op);

  Bus& bus_;
  Registers r_;
  bool halted_ = false;
};

}  // namespace emu::snes
