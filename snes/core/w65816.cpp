// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/w65816.h"

namespace emu::snes {

namespace {
constexpr u16 kVectorCopNative = 0xFFE4, kVectorBrkNative = 0xFFE6, kVectorNmiNative = 0xFFEA,
              kVectorIrqNative = 0xFFEE;
constexpr u16 kVectorCopEmulation = 0xFFF4, kVectorNmiEmulation = 0xFFFA, kVectorReset = 0xFFFC,
              kVectorIrqEmulation = 0xFFFE;  // (BRK shares IRQ's vector in emulation mode)
}  // namespace

void W65816::normalize() {
  if (r_.e) {
    r_.p |= FlagM | FlagX;
    r_.s = u16(0x0100 | (r_.s & 0xFF));
  }
  if (r_.p & FlagX) {
    r_.x &= 0xFF;
    r_.y &= 0xFF;
  }
}

void W65816::reset() {
  // (Two internal cycles, then three stack reads that write nothing, as the
  // chip does; then the vector.)
  idle();
  idle();
  r_.e = true;
  r_.d = 0;
  r_.dbr = 0;
  r_.pbr = 0;
  r_.p = u8((r_.p | FlagM | FlagX | FlagI) & ~FlagD);
  normalize();
  for (int i = 0; i < 3; ++i) {
    read(r_.s);
    r_.s = u16(0x0100 | u8(r_.s - 1));
  }
  const u8 lo = read(kVectorReset, Cycle::Vector);
  r_.pc = u16(lo | read(kVectorReset + 1, Cycle::Vector) << 8);
  waiting_ = stopped_ = false;
  nmi_pending_ = int_pending_ = false;
}

void W65816::push(u8 v) {
  write(r_.s, v);
  r_.s = r_.e ? u16(0x0100 | u8(r_.s - 1)) : u16(r_.s - 1);
}

u8 W65816::pull() {
  r_.s = r_.e ? u16(0x0100 | u8(r_.s + 1)) : u16(r_.s + 1);
  return read(r_.s);
}

void W65816::set_p(u8 value) {
  r_.p = value;
  normalize();
}

void W65816::step() {
  if (stopped_) {
    idle();
    return;
  }
  if (waiting_) {
    // WAI ends on any interrupt line, even IRQ with I set (then execution
    // simply continues after the WAI).
    if (!nmi_pending_ && !irq_line_) {
      idle();
      return;
    }
    waiting_ = false;
    idle();
    poll();
    int_pending_ = int_poll_;
  }
  if (int_pending_) {
    int_pending_ = false;
    if (nmi_pending_) {
      nmi_pending_ = false;
      interrupt(kVectorNmiNative, kVectorNmiEmulation, true);
      return;
    }
    if (irq_line_ && !(r_.p & FlagI)) {
      interrupt(kVectorIrqNative, kVectorIrqEmulation, true);
      return;
    }
  }
  execute(read(u32(r_.pbr) << 16 | r_.pc++, Cycle::Opcode));
  int_pending_ = int_poll_;
}

void W65816::interrupt(u16 native_vector, u16 emulation_vector, bool hardware) {
  if (hardware) {
    read(u32(r_.pbr) << 16 | r_.pc, Cycle::Opcode);  // the opcode it replaces
    idle();
  } else {
    fetch();  // BRK/COP's signature byte
  }
  if (!r_.e) push(r_.pbr);
  push(u8(r_.pc >> 8));
  push(u8(r_.pc));
  // Emulation mode: B (bit 4) tells BRK from IRQ on the stack.
  push(r_.e ? u8(hardware ? (r_.p & ~FlagX) : (r_.p | FlagX)) : r_.p);
  r_.p = u8((r_.p | FlagI) & ~FlagD);
  r_.pbr = 0;
  const u16 vector = r_.e ? emulation_vector : native_vector;
  const u8 lo = read(vector, Cycle::Vector);
  r_.pc = u16(lo | read(vector + 1, Cycle::Vector) << 8);
}

// ---- addressing -------------------------------------------------------------

W65816::Ea W65816::resolve(Mode mode, Access access) {
  const u32 bank = u32(r_.dbr) << 16;
  // An indexed address costs an extra cycle when it crosses a page, when the
  // index is 16 bits, and always for writes.
  auto index_penalty = [&](u16 base, u16 index) {
    if (access != Access::Read || !x8() || ((base + index) >> 8) != (base >> 8)) idle();
  };
  switch (mode) {
    case Mode::DirXInd: {
      const u8 offset = fetch();
      idle_dl();
      idle();
      // In emulation mode the pointer's second byte stays in the first one's
      // page, even when DL != 0 (hardware, per gilyon's cputest; SingleStepTests
      // and the datasheet say otherwise: w65816_test knows the cases).
      const u32 lo_addr = direct(u32(offset) + r_.x);
      const u32 hi_addr = r_.e ? (lo_addr & 0xFF00) | ((lo_addr + 1) & 0xFF) : direct(u32(offset) + r_.x + 1);
      const u8 lo = read(lo_addr);
      const u8 hi = read(hi_addr);
      return {Ea::Long, bank | u32(lo | hi << 8)};
    }
    case Mode::StackRel: {
      const u8 offset = fetch();
      idle();
      return {Ea::Bank0, u32(r_.s + offset) & 0xFFFF};
    }
    case Mode::Dir: {
      const u8 offset = fetch();
      idle_dl();
      return {Ea::Direct, offset};
    }
    case Mode::DirIndLong:
    case Mode::DirIndLongY: {
      const u8 offset = fetch();
      idle_dl();
      const u8 lo = read(direct_n(offset));
      const u8 hi = read(direct_n(offset + 1u));
      const u8 b = read(direct_n(offset + 2u));
      const u32 pointer = u32(lo | hi << 8 | b << 16);
      return {Ea::Long, (pointer + (mode == Mode::DirIndLongY ? r_.y : 0)) & 0xFFFFFF};
    }
    case Mode::Abs: return {Ea::Long, bank | fetch16()};
    case Mode::AbsLong: {
      const u16 w = fetch16();
      return {Ea::Long, u32(fetch()) << 16 | w};
    }
    case Mode::AbsLongX: {
      const u16 w = fetch16();
      return {Ea::Long, ((u32(fetch()) << 16 | w) + r_.x) & 0xFFFFFF};
    }
    case Mode::DirIndY:
    case Mode::DirInd: {
      const u8 offset = fetch();
      idle_dl();
      const u8 lo = read(direct(offset));
      const u8 hi = read(direct(offset + 1u));
      const u16 pointer = u16(lo | hi << 8);
      if (mode == Mode::DirInd) return {Ea::Long, bank | pointer};
      index_penalty(pointer, r_.y);
      return {Ea::Long, ((bank | pointer) + r_.y) & 0xFFFFFF};
    }
    case Mode::StackRelIndY: {
      const u8 offset = fetch();
      idle();
      const u8 lo = read(u16(r_.s + offset));
      const u8 hi = read(u16(r_.s + offset + 1));
      idle();
      return {Ea::Long, ((bank | u16(lo | hi << 8)) + r_.y) & 0xFFFFFF};
    }
    case Mode::DirX:
    case Mode::DirY: {
      const u8 offset = fetch();
      idle_dl();
      idle();
      return {Ea::Direct, u32(offset) + (mode == Mode::DirX ? r_.x : r_.y)};
    }
    case Mode::AbsX:
    case Mode::AbsY: {
      const u16 w = fetch16();
      const u16 index = mode == Mode::AbsX ? r_.x : r_.y;
      index_penalty(w, index);
      return {Ea::Long, ((bank | w) + index) & 0xFFFFFF};
    }
    case Mode::Imm: break;
  }
  return {Ea::Long, 0};  // (immediate operands are read by operand())
}

u16 W65816::load(const Ea& ea, bool wide) {
  const u8 lo = read(at(ea, 0));
  if (!wide) return lo;
  return u16(lo | read(at(ea, 1)) << 8);
}

void W65816::store(const Ea& ea, u16 value, bool wide) {
  write(at(ea, 0), u8(value));
  if (wide) write(at(ea, 1), u8(value >> 8));
}

u16 W65816::operand(Mode mode, bool wide) {
  if (mode == Mode::Imm) return wide ? fetch16() : fetch();
  return load(resolve(mode, Access::Read), wide);
}

template <class F>
void W65816::modify(Mode mode, F&& op) {
  const bool wide = !m8();
  const Ea ea = resolve(mode, Access::Modify);
  u16 v = load(ea, wide);
  idle();  // (emulation mode: a write cycle without VDA, internal to the chip)
  v = op(v, wide);
  if (wide) write(at(ea, 1), u8(v >> 8));
  write(at(ea, 0), u8(v));
}

// ---- arithmetic -------------------------------------------------------------

u16 W65816::adc(u16 a, u16 v, bool wide) {
  const int c = r_.p & FlagC;
  int result;
  if (!wide) {
    a &= 0xFF;
    v &= 0xFF;
    if (!(r_.p & FlagD)) {
      result = a + v + c;
    } else {
      result = (a & 0x0F) + (v & 0x0F) + c;
      if (result > 0x09) result += 0x06;
      const int carry = result > 0x0F;
      result = (a & 0xF0) + (v & 0xF0) + (carry << 4) + (result & 0x0F);
    }
    set_flag(FlagV, ~(a ^ v) & (a ^ result) & 0x80);
    if ((r_.p & FlagD) && result > 0x9F) result += 0x60;
    set_flag(FlagC, result > 0xFF);
    set_nz8(u8(result));
    return u16(result & 0xFF);
  }
  if (!(r_.p & FlagD)) {
    result = a + v + c;
  } else {
    result = (a & 0x000F) + (v & 0x000F) + c;
    if (result > 0x0009) result += 0x0006;
    int carry = result > 0x000F;
    result = (a & 0x00F0) + (v & 0x00F0) + (carry << 4) + (result & 0x000F);
    if (result > 0x009F) result += 0x0060;
    carry = result > 0x00FF;
    result = (a & 0x0F00) + (v & 0x0F00) + (carry << 8) + (result & 0x00FF);
    if (result > 0x09FF) result += 0x0600;
    carry = result > 0x0FFF;
    result = (a & 0xF000) + (v & 0xF000) + (carry << 12) + (result & 0x0FFF);
  }
  set_flag(FlagV, ~(a ^ v) & (a ^ result) & 0x8000);
  if ((r_.p & FlagD) && result > 0x9FFF) result += 0x6000;
  set_flag(FlagC, result > 0xFFFF);
  set_nz16(u16(result));
  return u16(result);
}

u16 W65816::sbc(u16 a, u16 v, bool wide) {
  const int c = r_.p & FlagC;
  int result;
  if (!wide) {
    a &= 0xFF;
    v = u16(~v & 0xFF);
    if (!(r_.p & FlagD)) {
      result = a + v + c;
    } else {
      result = (a & 0x0F) + (v & 0x0F) + c;
      if (result <= 0x0F) result -= 0x06;
      const int carry = result > 0x0F;
      result = (a & 0xF0) + (v & 0xF0) + (carry << 4) + (result & 0x0F);
    }
    set_flag(FlagV, ~(a ^ v) & (a ^ result) & 0x80);
    if ((r_.p & FlagD) && result <= 0xFF) result -= 0x60;
    set_flag(FlagC, result > 0xFF);
    set_nz8(u8(result));
    return u16(result & 0xFF);
  }
  v = u16(~v);
  if (!(r_.p & FlagD)) {
    result = a + v + c;
  } else {
    result = (a & 0x000F) + (v & 0x000F) + c;
    if (result <= 0x000F) result -= 0x0006;
    int carry = result > 0x000F;
    result = (a & 0x00F0) + (v & 0x00F0) + (carry << 4) + (result & 0x000F);
    if (result <= 0x00FF) result -= 0x0060;
    carry = result > 0x00FF;
    result = (a & 0x0F00) + (v & 0x0F00) + (carry << 8) + (result & 0x00FF);
    if (result <= 0x0FFF) result -= 0x0600;
    carry = result > 0x0FFF;
    result = (a & 0xF000) + (v & 0xF000) + (carry << 12) + (result & 0x0FFF);
  }
  set_flag(FlagV, ~(a ^ v) & (a ^ result) & 0x8000);
  if ((r_.p & FlagD) && result <= 0xFFFF) result -= 0x6000;
  set_flag(FlagC, result > 0xFFFF);
  set_nz16(u16(result));
  return u16(result);
}

void W65816::compare(u16 reg, u16 v, bool wide) {
  if (wide) {
    const int r = int(reg) - int(v);
    set_flag(FlagC, r >= 0);
    set_nz16(u16(r));
  } else {
    const int r = int(reg & 0xFF) - int(v & 0xFF);
    set_flag(FlagC, r >= 0);
    set_nz8(u8(r));
  }
}

void W65816::alu(u8 group, u16 v) {
  const bool wide = !m8();
  const u16 a = wide ? r_.a : u16(r_.a & 0xFF);
  u16 result = a;
  switch (group) {
    case 0: result = a | v; set_nz(result, wide); break;      // ORA
    case 1: result = a & v; set_nz(result, wide); break;      // AND
    case 2: result = a ^ v; set_nz(result, wide); break;      // EOR
    case 3: result = adc(a, v, wide); break;                  // ADC
    case 5: result = v; set_nz(result, wide); break;          // LDA
    case 6: compare(a, v, wide); return;                      // CMP
    case 7: result = sbc(a, v, wide); break;                  // SBC
    default: return;
  }
  r_.a = wide ? result : u16((r_.a & 0xFF00) | (result & 0xFF));
}

// ---- control flow -------------------------------------------------------------

void W65816::branch(bool taken) {
  const s8 offset = s8(fetch());
  if (!taken) return;
  const u16 target = u16(r_.pc + offset);
  idle();
  if (r_.e && (target & 0xFF00) != (r_.pc & 0xFF00)) idle();
  r_.pc = target;
}

void W65816::block_move(int step) {
  const u8 dest = fetch();
  const u8 source = fetch();
  r_.dbr = dest;
  const u8 v = read(u32(source) << 16 | r_.x);
  write(u32(dest) << 16 | r_.y, v);
  idle();
  if (x8()) {
    r_.x = u8(r_.x + step);
    r_.y = u8(r_.y + step);
  } else {
    r_.x = u16(r_.x + step);
    r_.y = u16(r_.y + step);
  }
  idle();
  if (r_.a-- != 0) r_.pc = u16(r_.pc - 3);  // the next byte: the same instruction again
}

// ---- the instructions ----------------------------------------------------------

void W65816::execute(u8 op) {
  // The eight accumulator operations share one layout: bits 5-7 the
  // operation, bits 0-4 the addressing mode.
  static constexpr Mode kGroupModes[32] = {
      Mode::Imm,     Mode::DirXInd,  Mode::Imm, Mode::StackRel,     Mode::Imm,  Mode::Dir,  Mode::Imm,
      Mode::DirIndLong, Mode::Imm,   Mode::Imm, Mode::Imm,          Mode::Imm,  Mode::Imm,  Mode::Abs,
      Mode::Imm,     Mode::AbsLong,  Mode::Imm, Mode::DirIndY,      Mode::DirInd, Mode::StackRelIndY,
      Mode::Imm,     Mode::DirX,     Mode::Imm, Mode::DirIndLongY,  Mode::Imm,  Mode::AbsY, Mode::Imm,
      Mode::Imm,     Mode::Imm,      Mode::AbsX, Mode::Imm,         Mode::AbsLongX};
  const u8 low = op & 0x1F;
  const bool group_op = ((low & 1) && (low & 0x0F) != 0x0B) || low == 0x12;  // (xB: other instructions)
  if (group_op && op != 0x89) {
    const u8 group = op >> 5;
    const Mode mode = kGroupModes[low];
    const bool wide = !m8();
    if (group == 4) {  // STA
      store(resolve(mode, Access::Write), r_.a, wide);
      return;
    }
    alu(group, operand(mode, wide));
    return;
  }

  const bool mw = !m8();  // 16-bit accumulator/memory
  const bool xw = !x8();  // 16-bit index registers

  auto shift_left = [this](u16 v, bool wide, bool rotate) -> u16 {
    const u16 top = wide ? 0x8000 : 0x80;
    const u16 carry_in = rotate && (r_.p & FlagC) ? 1 : 0;
    set_flag(FlagC, v & top);
    v = u16((v << 1) | carry_in);
    if (!wide) v &= 0xFF;
    set_nz(v, wide);
    return v;
  };
  auto shift_right = [this](u16 v, bool wide, bool rotate) -> u16 {
    const u16 carry_in = rotate && (r_.p & FlagC) ? (wide ? 0x8000 : 0x80) : 0;
    set_flag(FlagC, v & 1);
    v = u16((v >> 1) | carry_in);
    set_nz(v, wide);
    return v;
  };
  auto asl = [&](u16 v, bool wide) { return shift_left(v, wide, false); };
  auto rol = [&](u16 v, bool wide) { return shift_left(v, wide, true); };
  auto lsr = [&](u16 v, bool wide) { return shift_right(v, wide, false); };
  auto ror = [&](u16 v, bool wide) { return shift_right(v, wide, true); };
  auto inc = [&](u16 v, bool wide) {
    v = wide ? u16(v + 1) : u16((v + 1) & 0xFF);
    set_nz(v, wide);
    return v;
  };
  auto dec = [&](u16 v, bool wide) {
    v = wide ? u16(v - 1) : u16((v - 1) & 0xFF);
    set_nz(v, wide);
    return v;
  };
  auto tsb = [&](u16 v, bool wide) {
    const u16 a = wide ? r_.a : u16(r_.a & 0xFF);
    set_flag(FlagZ, (a & v) == 0);
    return u16(v | a);
  };
  auto trb = [&](u16 v, bool wide) {
    const u16 a = wide ? r_.a : u16(r_.a & 0xFF);
    set_flag(FlagZ, (a & v) == 0);
    return u16(v & ~a);
  };
  // The accumulator form of a read-modify-write instruction.
  auto on_a = [&](auto&& fn) {
    idle();
    if (mw) {
      r_.a = fn(r_.a, true);
    } else {
      r_.a = u16((r_.a & 0xFF00) | fn(u16(r_.a & 0xFF), false));
    }
  };
  auto bit = [&](Mode mode) {
    const u16 v = operand(mode, mw);
    const u16 a = mw ? r_.a : u16(r_.a & 0xFF);
    set_flag(FlagZ, (a & v) == 0);
    if (mode != Mode::Imm) {
      set_flag(FlagN, mw ? (v & 0x8000) : (v & 0x80));
      set_flag(FlagV, mw ? (v & 0x4000) : (v & 0x40));
    }
  };
  auto load_index = [&](u16& reg, Mode mode) {
    reg = operand(mode, xw);
    set_nz(reg, xw);
  };
  auto store_index = [&](u16 reg, Mode mode) { store(resolve(mode, Access::Write), reg, xw); };
  auto stz = [&](Mode mode) { store(resolve(mode, Access::Write), 0, mw); };
  // INX/DEX/... and the transfers into an index register (width X).
  auto set_index = [&](u16& reg, u16 v) {
    reg = xw ? v : u16(v & 0xFF);
    set_nz(reg, xw);
  };
  auto set_a = [&](u16 v) {  // a transfer into A (width M)
    if (mw) {
      r_.a = v;
      set_nz16(v);
    } else {
      r_.a = u16((r_.a & 0xFF00) | (v & 0xFF));
      set_nz8(u8(v));
    }
  };
  auto push_reg = [&](u16 v, bool wide) {
    idle();
    if (wide) push(u8(v >> 8));
    push(u8(v));
  };
  auto pull_reg = [&](bool wide) -> u16 {
    idle();
    idle();
    const u8 lo = pull();
    const u16 v = wide ? u16(lo | pull() << 8) : lo;
    set_nz(v, wide);
    return v;
  };
  auto flag_op = [&](u8 flag, bool on) {
    idle();
    set_flag(flag, on);
  };

  switch (op) {
    // --- read-modify-write ---
    case 0x06: modify(Mode::Dir, asl); break;
    case 0x0E: modify(Mode::Abs, asl); break;
    case 0x16: modify(Mode::DirX, asl); break;
    case 0x1E: modify(Mode::AbsX, asl); break;
    case 0x0A: on_a(asl); break;
    case 0x26: modify(Mode::Dir, rol); break;
    case 0x2E: modify(Mode::Abs, rol); break;
    case 0x36: modify(Mode::DirX, rol); break;
    case 0x3E: modify(Mode::AbsX, rol); break;
    case 0x2A: on_a(rol); break;
    case 0x46: modify(Mode::Dir, lsr); break;
    case 0x4E: modify(Mode::Abs, lsr); break;
    case 0x56: modify(Mode::DirX, lsr); break;
    case 0x5E: modify(Mode::AbsX, lsr); break;
    case 0x4A: on_a(lsr); break;
    case 0x66: modify(Mode::Dir, ror); break;
    case 0x6E: modify(Mode::Abs, ror); break;
    case 0x76: modify(Mode::DirX, ror); break;
    case 0x7E: modify(Mode::AbsX, ror); break;
    case 0x6A: on_a(ror); break;
    case 0xE6: modify(Mode::Dir, inc); break;
    case 0xEE: modify(Mode::Abs, inc); break;
    case 0xF6: modify(Mode::DirX, inc); break;
    case 0xFE: modify(Mode::AbsX, inc); break;
    case 0x1A: on_a(inc); break;
    case 0xC6: modify(Mode::Dir, dec); break;
    case 0xCE: modify(Mode::Abs, dec); break;
    case 0xD6: modify(Mode::DirX, dec); break;
    case 0xDE: modify(Mode::AbsX, dec); break;
    case 0x3A: on_a(dec); break;
    case 0x04: modify(Mode::Dir, tsb); break;
    case 0x0C: modify(Mode::Abs, tsb); break;
    case 0x14: modify(Mode::Dir, trb); break;
    case 0x1C: modify(Mode::Abs, trb); break;

    // --- BIT, loads and stores of the index registers, STZ ---
    case 0x24: bit(Mode::Dir); break;
    case 0x2C: bit(Mode::Abs); break;
    case 0x34: bit(Mode::DirX); break;
    case 0x3C: bit(Mode::AbsX); break;
    case 0x89: bit(Mode::Imm); break;
    case 0xA2: load_index(r_.x, Mode::Imm); break;
    case 0xA6: load_index(r_.x, Mode::Dir); break;
    case 0xB6: load_index(r_.x, Mode::DirY); break;
    case 0xAE: load_index(r_.x, Mode::Abs); break;
    case 0xBE: load_index(r_.x, Mode::AbsY); break;
    case 0xA0: load_index(r_.y, Mode::Imm); break;
    case 0xA4: load_index(r_.y, Mode::Dir); break;
    case 0xB4: load_index(r_.y, Mode::DirX); break;
    case 0xAC: load_index(r_.y, Mode::Abs); break;
    case 0xBC: load_index(r_.y, Mode::AbsX); break;
    case 0x86: store_index(r_.x, Mode::Dir); break;
    case 0x96: store_index(r_.x, Mode::DirY); break;
    case 0x8E: store_index(r_.x, Mode::Abs); break;
    case 0x84: store_index(r_.y, Mode::Dir); break;
    case 0x94: store_index(r_.y, Mode::DirX); break;
    case 0x8C: store_index(r_.y, Mode::Abs); break;
    case 0x64: stz(Mode::Dir); break;
    case 0x74: stz(Mode::DirX); break;
    case 0x9C: stz(Mode::Abs); break;
    case 0x9E: stz(Mode::AbsX); break;
    case 0xE0: compare(r_.x, operand(Mode::Imm, xw), xw); break;
    case 0xE4: compare(r_.x, operand(Mode::Dir, xw), xw); break;
    case 0xEC: compare(r_.x, operand(Mode::Abs, xw), xw); break;
    case 0xC0: compare(r_.y, operand(Mode::Imm, xw), xw); break;
    case 0xC4: compare(r_.y, operand(Mode::Dir, xw), xw); break;
    case 0xCC: compare(r_.y, operand(Mode::Abs, xw), xw); break;

    // --- branches and jumps ---
    case 0x10: branch(!(r_.p & FlagN)); break;
    case 0x30: branch(r_.p & FlagN); break;
    case 0x50: branch(!(r_.p & FlagV)); break;
    case 0x70: branch(r_.p & FlagV); break;
    case 0x90: branch(!(r_.p & FlagC)); break;
    case 0xB0: branch(r_.p & FlagC); break;
    case 0xD0: branch(!(r_.p & FlagZ)); break;
    case 0xF0: branch(r_.p & FlagZ); break;
    case 0x80: branch(true); break;
    case 0x82: {  // BRL
      const u16 offset = fetch16();
      idle();
      r_.pc = u16(r_.pc + offset);
      break;
    }
    case 0x4C: r_.pc = fetch16(); break;  // JMP a
    case 0x5C: {                          // JML al
      const u16 w = fetch16();
      r_.pbr = fetch();
      r_.pc = w;
      break;
    }
    case 0x6C: {  // JMP (a)
      const u16 pointer = fetch16();
      const u8 lo = read(pointer);
      r_.pc = u16(lo | read(u16(pointer + 1)) << 8);
      break;
    }
    case 0x7C: {  // JMP (a,x)
      const u16 pointer = fetch16();
      idle();
      const u32 bank = u32(r_.pbr) << 16;
      const u8 lo = read(bank | u16(pointer + r_.x));
      r_.pc = u16(lo | read(bank | u16(pointer + r_.x + 1)) << 8);
      break;
    }
    case 0xDC: {  // JML [a]
      const u16 pointer = fetch16();
      const u8 lo = read(pointer);
      const u8 hi = read(u16(pointer + 1));
      r_.pbr = read(u16(pointer + 2));
      r_.pc = u16(lo | hi << 8);
      break;
    }
    case 0x20: {  // JSR a
      const u16 w = fetch16();
      idle();
      const u16 ret = u16(r_.pc - 1);
      push(u8(ret >> 8));
      push(u8(ret));
      r_.pc = w;
      break;
    }
    case 0xFC: {  // JSR (a,x)
      const u8 lo = fetch();
      push_n(u8(r_.pc >> 8));  // (the return address - 1: this operand's last byte)
      push_n(u8(r_.pc));
      const u16 pointer = u16(lo | fetch() << 8);
      idle();
      const u32 bank = u32(r_.pbr) << 16;
      const u8 tlo = read(bank | u16(pointer + r_.x));
      r_.pc = u16(tlo | read(bank | u16(pointer + r_.x + 1)) << 8);
      stack_page();
      break;
    }
    case 0x22: {  // JSL al
      const u16 w = fetch16();
      push_n(r_.pbr);
      idle();
      const u8 b = fetch();
      const u16 ret = u16(r_.pc - 1);
      push_n(u8(ret >> 8));
      push_n(u8(ret));
      r_.pc = w;
      r_.pbr = b;
      stack_page();
      break;
    }
    case 0x60: {  // RTS
      idle();
      idle();
      const u8 lo = pull();
      const u8 hi = pull();
      idle();
      r_.pc = u16((lo | hi << 8) + 1);
      break;
    }
    case 0x6B: {  // RTL
      idle();
      idle();
      const u8 lo = pull_n();
      const u8 hi = pull_n();
      r_.pbr = pull_n();
      r_.pc = u16((lo | hi << 8) + 1);
      stack_page();
      break;
    }
    case 0x40: {  // RTI
      idle();
      idle();
      set_p(pull());
      const u8 lo = pull();
      const u8 hi = pull();
      r_.pc = u16(lo | hi << 8);
      if (!r_.e) r_.pbr = pull();
      break;
    }
    case 0x00: interrupt(kVectorBrkNative, kVectorIrqEmulation, false); break;  // BRK
    case 0x02: interrupt(kVectorCopNative, kVectorCopEmulation, false); break;  // COP

    // --- the stack ---
    case 0x08: idle(); push(r_.p); break;  // PHP (emulation mode: M and X read as 1, the B bit)
    case 0x28: idle(); idle(); set_p(pull()); break;  // PLP
    case 0x48: push_reg(r_.a, mw); break;  // PHA
    case 0xDA: push_reg(r_.x, xw); break;  // PHX
    case 0x5A: push_reg(r_.y, xw); break;  // PHY
    case 0x68: {                           // PLA
      const u16 v = pull_reg(mw);
      r_.a = mw ? v : u16((r_.a & 0xFF00) | v);
      break;
    }
    case 0xFA: r_.x = pull_reg(xw); break;  // PLX
    case 0x7A: r_.y = pull_reg(xw); break;  // PLY
    case 0x8B: idle(); push(r_.dbr); break;  // PHB
    case 0x4B: idle(); push(r_.pbr); break;  // PHK
    case 0xAB: {                             // PLB
      idle();
      idle();
      r_.dbr = pull_n();
      stack_page();
      set_nz8(r_.dbr);
      break;
    }
    case 0x0B: {  // PHD
      idle();
      push_n(u8(r_.d >> 8));
      push_n(u8(r_.d));
      stack_page();
      break;
    }
    case 0x2B: {  // PLD
      idle();
      idle();
      const u8 lo = pull_n();
      r_.d = u16(lo | pull_n() << 8);
      stack_page();
      set_nz16(r_.d);
      break;
    }
    case 0xF4: {  // PEA
      const u16 w = fetch16();
      push_n(u8(w >> 8));
      push_n(u8(w));
      stack_page();
      break;
    }
    case 0xD4: {  // PEI
      const u8 offset = fetch();
      idle_dl();
      const u8 lo = read(direct_n(offset));
      const u8 hi = read(direct_n(offset + 1u));
      push_n(hi);
      push_n(lo);
      stack_page();
      break;
    }
    case 0x62: {  // PER
      const u16 offset = fetch16();
      idle();
      const u16 v = u16(r_.pc + offset);
      push_n(u8(v >> 8));
      push_n(u8(v));
      stack_page();
      break;
    }

    // --- registers ---
    case 0xAA: idle(); set_index(r_.x, r_.a); break;  // TAX
    case 0xA8: idle(); set_index(r_.y, r_.a); break;  // TAY
    case 0xBA: idle(); set_index(r_.x, r_.s); break;  // TSX
    case 0x9B: idle(); set_index(r_.y, r_.x); break;  // TXY
    case 0xBB: idle(); set_index(r_.x, r_.y); break;  // TYX
    case 0x8A: idle(); set_a(r_.x); break;            // TXA
    case 0x98: idle(); set_a(r_.y); break;            // TYA
    case 0x9A:                                        // TXS
      idle();
      r_.s = r_.e ? u16(0x0100 | (r_.x & 0xFF)) : r_.x;
      break;
    case 0x1B:  // TCS
      idle();
      r_.s = r_.e ? u16(0x0100 | (r_.a & 0xFF)) : r_.a;
      break;
    case 0x3B: idle(); r_.a = r_.s; set_nz16(r_.a); break;  // TSC
    case 0x5B: idle(); r_.d = r_.a; set_nz16(r_.d); break;  // TCD
    case 0x7B: idle(); r_.a = r_.d; set_nz16(r_.a); break;  // TDC
    case 0xEB:                                              // XBA
      idle();
      idle();
      r_.a = u16(r_.a >> 8 | r_.a << 8);
      set_nz8(u8(r_.a));
      break;
    case 0xE8: idle(); set_index(r_.x, u16(r_.x + 1)); break;  // INX
    case 0xC8: idle(); set_index(r_.y, u16(r_.y + 1)); break;  // INY
    case 0xCA: idle(); set_index(r_.x, u16(r_.x - 1)); break;  // DEX
    case 0x88: idle(); set_index(r_.y, u16(r_.y - 1)); break;  // DEY

    // --- flags and modes ---
    case 0x18: flag_op(FlagC, false); break;
    case 0x38: flag_op(FlagC, true); break;
    case 0x58: flag_op(FlagI, false); break;
    case 0x78: flag_op(FlagI, true); break;
    case 0xD8: flag_op(FlagD, false); break;
    case 0xF8: flag_op(FlagD, true); break;
    case 0xB8: flag_op(FlagV, false); break;
    case 0xC2: {  // REP
      const u8 v = fetch();
      idle();
      set_p(u8(r_.p & ~v));
      break;
    }
    case 0xE2: {  // SEP
      const u8 v = fetch();
      idle();
      set_p(u8(r_.p | v));
      break;
    }
    case 0xFB: {  // XCE
      idle();
      const bool carry = r_.p & FlagC;
      set_flag(FlagC, r_.e);
      r_.e = carry;
      if (r_.e) r_.p |= FlagM | FlagX;
      normalize();
      break;
    }

    // --- the rest ---
    case 0xEA: idle(); break;  // NOP
    case 0x42:  // WDM (reserved): a 2-byte NOP whose second cycle is internal
      idle();
      ++r_.pc;
      break;
    case 0xCB:                  // WAI
      idle();
      idle();
      waiting_ = true;
      break;
    case 0xDB:  // STP
      idle();
      idle();
      stopped_ = true;
      break;
    case 0x54: block_move(+1); break;  // MVN
    case 0x44: block_move(-1); break;  // MVP
    default: break;  // (every opcode is handled above or by the groups)
  }
}

void W65816::serialize(Archive& ar) {
  ar.io(r_.a);
  ar.io(r_.x);
  ar.io(r_.y);
  ar.io(r_.s);
  ar.io(r_.d);
  ar.io(r_.pc);
  ar.io(r_.dbr);
  ar.io(r_.pbr);
  ar.io(r_.p);
  ar.io(r_.e);
  ar.io(nmi_pending_);
  ar.io(irq_line_);
  ar.io(int_poll_);
  ar.io(int_pending_);
  ar.io(waiting_);
  ar.io(stopped_);
}

}  // namespace emu::snes
