// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/spc700.h"

namespace emu::snes {

void Spc700::reset() {
  halted_ = false;
  const u8 lo = read(0xFFFE);
  r_.pc = u16(lo | read(0xFFFF) << 8);
}

void Spc700::step() {
  if (halted_) {  // SLEEP/STOP: the chip keeps cycling without executing
    dummy_pc();
    idle();
    return;
  }
  execute(fetch());
}

u8 Spc700::adc(u8 a, u8 b) {
  const int r = a + b + (r_.psw & FlagC);
  set_flag(FlagC, r > 0xFF);
  set_flag(FlagH, (a ^ b ^ r) & 0x10);
  set_flag(FlagV, ~(a ^ b) & (a ^ r) & 0x80);
  set_nz(u8(r));
  return u8(r);
}

u8 Spc700::alu(int op, u8 a, u8 b) {
  switch (op) {
    case 0: a |= b; break;
    case 1: a &= b; break;
    case 2: a ^= b; break;
    case 3: {  // CMP: flags only
      const int r = a - b;
      set_flag(FlagC, r >= 0);
      set_nz(u8(r));
      return a;
    }
    case 4: return adc(a, b);
    case 5: return adc(a, u8(~b));  // SBC
    default: break;
  }
  set_nz(a);
  return a;
}

void Spc700::branch(bool taken) {
  const s8 offset = s8(fetch());
  if (!taken) return;
  idle();
  idle();
  r_.pc = u16(r_.pc + offset);
}

void Spc700::execute(u8 op) {
  u8& A = r_.a;
  u8& X = r_.x;
  u8& Y = r_.y;

  // --- the six accumulator operations: rows 0-B, columns 4-9 ---
  const int hi = op >> 4, lo = op & 0x0F;
  if (hi <= 0xB && lo >= 4 && lo <= 9) {
    const int group = hi >> 1;  // OR AND EOR CMP ADC SBC
    const bool odd = hi & 1;
    auto apply_a = [&](u8 v) {
      const u8 r = alu(group, A, v);
      if (group != 3) A = r;
    };
    if (!odd) {
      switch (lo) {
        case 4: apply_a(read(dp(fetch()))); return;  // A, dp
        case 5: apply_a(read(fetch16())); return;    // A, !abs
        case 6: dummy_pc(); apply_a(read(dp(X))); return;  // A, (X)
        case 7: {                                    // A, [dp+X]
          const u8 d = fetch();
          idle();
          const u8 plo = read(dp(u8(d + X)));
          const u8 phi = read(dp(u8(d + X + 1)));
          apply_a(read(u16(plo | phi << 8)));
          return;
        }
        case 8: apply_a(fetch()); return;  // A, #imm
        case 9: {                          // dp, dp
          const u8 src = read(dp(fetch()));
          const u16 dst = dp(fetch());
          const u8 r = alu(group, read(dst), src);
          if (group == 3) idle(); else write(dst, r);
          return;
        }
        default: break;
      }
    } else {
      switch (lo) {
        case 4: {  // A, dp+X
          const u8 d = fetch();
          idle();
          apply_a(read(dp(u8(d + X))));
          return;
        }
        case 5: case 6: {  // A, !abs+X / !abs+Y
          const u16 a = fetch16();
          idle();
          apply_a(read(u16(a + (lo == 5 ? X : Y))));
          return;
        }
        case 7: {  // A, [dp]+Y
          const u8 d = fetch();
          idle();
          const u8 plo = read(dp(d));
          const u8 phi = read(dp(u8(d + 1)));
          apply_a(read(u16((plo | phi << 8) + Y)));
          return;
        }
        case 8: {  // dp, #imm
          const u8 imm = fetch();
          const u16 dst = dp(fetch());
          const u8 r = alu(group, read(dst), imm);
          if (group == 3) idle(); else write(dst, r);
          return;
        }
        case 9: {  // (X), (Y)
          dummy_pc();
          const u8 src = read(dp(Y));
          const u16 dst = dp(X);
          const u8 r = alu(group, read(dst), src);
          if (group == 3) idle(); else write(dst, r);
          return;
        }
        default: break;
      }
    }
  }

  // --- shifts, rotates, increments: dp / !abs / dp+X / register ---
  auto asl = [&](u8 v) { set_flag(FlagC, v & 0x80); v = u8(v << 1); set_nz(v); return v; };
  auto rol = [&](u8 v) { const u8 c = r_.psw & FlagC; set_flag(FlagC, v & 0x80); v = u8(v << 1 | c); set_nz(v); return v; };
  auto lsr = [&](u8 v) { set_flag(FlagC, v & 1); v = u8(v >> 1); set_nz(v); return v; };
  auto ror = [&](u8 v) { const u8 c = r_.psw & FlagC; set_flag(FlagC, v & 1); v = u8(v >> 1 | c << 7); set_nz(v); return v; };
  auto inc = [&](u8 v) { v = u8(v + 1); set_nz(v); return v; };
  auto dec = [&](u8 v) { v = u8(v - 1); set_nz(v); return v; };
  auto modify_dp = [&](auto fn) { const u16 a = dp(fetch()); write(a, fn(read(a))); };
  auto modify_abs = [&](auto fn) { const u16 a = fetch16(); write(a, fn(read(a))); };
  auto modify_dpx = [&](auto fn) { const u8 d = fetch(); idle(); const u16 a = dp(u8(d + X)); write(a, fn(read(a))); };
  auto modify_reg = [&](u8& reg, auto fn) { dummy_pc(); reg = fn(reg); };

  // --- stores: the destination is read first (and discarded) ---
  auto store_dp = [&](u8 v) { const u16 a = dp(fetch()); read(a); write(a, v); };
  auto store_abs = [&](u8 v) { const u16 a = fetch16(); read(a); write(a, v); };
  auto store_dp_index = [&](u8 index, u8 v) { const u8 d = fetch(); idle(); const u16 a = dp(u8(d + index)); read(a); write(a, v); };
  auto store_abs_index = [&](u8 index, u8 v) { const u16 base = fetch16(); idle(); const u16 a = u16(base + index); read(a); write(a, v); };

  auto load = [&](u8& reg, u8 v) { reg = v; set_nz(v); };
  auto compare = [&](u8 reg, u8 v) { alu(3, reg, v); };

  // Bit addressing (OR1, MOV1, ...): a 13-bit address and a bit number.
  auto bit_operand = [&](u16& addr, int& bit) {
    const u16 w = fetch16();
    addr = w & 0x1FFF;
    bit = w >> 13;
  };

  auto tcall = [&](int n) {
    dummy_pc();
    idle();
    push(u8(r_.pc >> 8));
    push(u8(r_.pc));
    idle();
    const u16 vector = u16(0xFFDE - 2 * n);
    const u8 vlo = read(vector);
    r_.pc = u16(vlo | read(u16(vector + 1)) << 8);
  };

  if (lo == 0x01) {  // TCALL n
    tcall(hi);
    return;
  }
  if (lo == 0x02) {  // SET1 / CLR1 dp.bit
    const u16 a = dp(fetch());
    const u8 v = read(a);
    const u8 mask = u8(1 << (hi >> 1));
    write(a, (hi & 1) ? u8(v & ~mask) : u8(v | mask));
    return;
  }
  if (lo == 0x03) {  // BBS / BBC dp.bit, rel
    const u8 v = read(dp(fetch()));
    idle();
    const bool set = v & (1 << (hi >> 1));
    branch((hi & 1) ? !set : set);
    return;
  }

  switch (op) {
    case 0x00: dummy_pc(); break;  // NOP

    // Branches
    case 0x10: branch(!(r_.psw & FlagN)); break;
    case 0x30: branch(r_.psw & FlagN); break;
    case 0x50: branch(!(r_.psw & FlagV)); break;
    case 0x70: branch(r_.psw & FlagV); break;
    case 0x90: branch(!(r_.psw & FlagC)); break;
    case 0xB0: branch(r_.psw & FlagC); break;
    case 0xD0: branch(!(r_.psw & FlagZ)); break;
    case 0xF0: branch(r_.psw & FlagZ); break;
    case 0x2F: branch(true); break;  // BRA
    case 0x2E: {                     // CBNE dp, rel
      const u8 v = read(dp(fetch()));
      idle();
      branch(A != v);
      break;
    }
    case 0xDE: {  // CBNE dp+X, rel
      const u8 d = fetch();
      idle();
      const u8 v = read(dp(u8(d + X)));
      idle();
      branch(A != v);
      break;
    }
    case 0x6E: {  // DBNZ dp, rel
      const u16 a = dp(fetch());
      const u8 v = u8(read(a) - 1);
      write(a, v);
      branch(v != 0);
      break;
    }
    case 0xFE:  // DBNZ Y, rel
      dummy_pc();
      idle();
      --Y;
      branch(Y != 0);
      break;

    // Jumps, calls, returns
    case 0x5F: r_.pc = fetch16(); break;  // JMP !abs
    case 0x1F: {                          // JMP [!abs+X]
      const u16 a = u16(fetch16() + X);
      idle();
      const u8 plo = read(a);
      r_.pc = u16(plo | read(u16(a + 1)) << 8);
      break;
    }
    case 0x3F: {  // CALL !abs
      const u16 target = fetch16();
      idle();
      push(u8(r_.pc >> 8));
      push(u8(r_.pc));
      idle();
      idle();
      r_.pc = target;
      break;
    }
    case 0x4F: {  // PCALL up
      const u8 u = fetch();
      idle();
      push(u8(r_.pc >> 8));
      push(u8(r_.pc));
      idle();
      r_.pc = u16(0xFF00 | u);
      break;
    }
    case 0x0F: {  // BRK
      dummy_pc();
      push(u8(r_.pc >> 8));
      push(u8(r_.pc));
      push(r_.psw);
      idle();
      const u8 vlo = read(0xFFDE);
      r_.pc = u16(vlo | read(0xFFDF) << 8);
      r_.psw = u8((r_.psw | FlagB) & ~FlagI);
      break;
    }
    case 0x6F: {  // RET
      dummy_pc();
      idle();
      const u8 plo = pull();
      r_.pc = u16(plo | pull() << 8);
      break;
    }
    case 0x7F: {  // RETI
      dummy_pc();
      idle();
      r_.psw = pull();
      const u8 plo = pull();
      r_.pc = u16(plo | pull() << 8);
      break;
    }

    // Stack
    case 0x0D: dummy_pc(); push(r_.psw); idle(); break;
    case 0x2D: dummy_pc(); push(A); idle(); break;
    case 0x4D: dummy_pc(); push(X); idle(); break;
    case 0x6D: dummy_pc(); push(Y); idle(); break;
    case 0x8E: dummy_pc(); idle(); r_.psw = pull(); break;
    case 0xAE: dummy_pc(); idle(); A = pull(); break;
    case 0xCE: dummy_pc(); idle(); X = pull(); break;
    case 0xEE: dummy_pc(); idle(); Y = pull(); break;

    // Shifts and increments
    case 0x0B: modify_dp(asl); break;
    case 0x0C: modify_abs(asl); break;
    case 0x1B: modify_dpx(asl); break;
    case 0x1C: modify_reg(A, asl); break;
    case 0x2B: modify_dp(rol); break;
    case 0x2C: modify_abs(rol); break;
    case 0x3B: modify_dpx(rol); break;
    case 0x3C: modify_reg(A, rol); break;
    case 0x4B: modify_dp(lsr); break;
    case 0x4C: modify_abs(lsr); break;
    case 0x5B: modify_dpx(lsr); break;
    case 0x5C: modify_reg(A, lsr); break;
    case 0x6B: modify_dp(ror); break;
    case 0x6C: modify_abs(ror); break;
    case 0x7B: modify_dpx(ror); break;
    case 0x7C: modify_reg(A, ror); break;
    case 0x8B: modify_dp(dec); break;
    case 0x8C: modify_abs(dec); break;
    case 0x9B: modify_dpx(dec); break;
    case 0x9C: modify_reg(A, dec); break;
    case 0xAB: modify_dp(inc); break;
    case 0xAC: modify_abs(inc); break;
    case 0xBB: modify_dpx(inc); break;
    case 0xBC: modify_reg(A, inc); break;
    case 0x1D: modify_reg(X, dec); break;
    case 0x3D: modify_reg(X, inc); break;
    case 0xDC: modify_reg(Y, dec); break;
    case 0xFC: modify_reg(Y, inc); break;

    // TSET1 / TCLR1 !abs: flags from A - mem; the location read twice
    case 0x0E: case 0x4E: {
      const u16 a = fetch16();
      const u8 v = read(a);
      set_nz(u8(A - v));
      read(a);
      write(a, op == 0x0E ? u8(v | A) : u8(v & ~A));
      break;
    }

    // Compares of X and Y
    case 0xC8: compare(X, fetch()); break;
    case 0x3E: compare(X, read(dp(fetch()))); break;
    case 0x1E: compare(X, read(fetch16())); break;
    case 0xAD: compare(Y, fetch()); break;
    case 0x7E: compare(Y, read(dp(fetch()))); break;
    case 0x5E: compare(Y, read(fetch16())); break;

    // Loads
    case 0xE8: load(A, fetch()); break;
    case 0xE4: load(A, read(dp(fetch()))); break;
    case 0xE5: load(A, read(fetch16())); break;
    case 0xE6: dummy_pc(); load(A, read(dp(X))); break;
    case 0xE7: {  // MOV A, [dp+X]
      const u8 d = fetch();
      idle();
      const u8 plo = read(dp(u8(d + X)));
      const u8 phi = read(dp(u8(d + X + 1)));
      load(A, read(u16(plo | phi << 8)));
      break;
    }
    case 0xF4: { const u8 d = fetch(); idle(); load(A, read(dp(u8(d + X)))); break; }
    case 0xF5: { const u16 a = fetch16(); idle(); load(A, read(u16(a + X))); break; }
    case 0xF6: { const u16 a = fetch16(); idle(); load(A, read(u16(a + Y))); break; }
    case 0xF7: {  // MOV A, [dp]+Y
      const u8 d = fetch();
      idle();
      const u8 plo = read(dp(d));
      const u8 phi = read(dp(u8(d + 1)));
      load(A, read(u16((plo | phi << 8) + Y)));
      break;
    }
    case 0xBF: {  // MOV A, (X)+
      dummy_pc();
      const u8 v = read(dp(X));
      idle();
      ++X;
      load(A, v);
      break;
    }
    case 0xCD: load(X, fetch()); break;
    case 0xF8: load(X, read(dp(fetch()))); break;
    case 0xF9: { const u8 d = fetch(); idle(); load(X, read(dp(u8(d + Y)))); break; }
    case 0xE9: load(X, read(fetch16())); break;
    case 0x8D: load(Y, fetch()); break;
    case 0xEB: load(Y, read(dp(fetch()))); break;
    case 0xFB: { const u8 d = fetch(); idle(); load(Y, read(dp(u8(d + X)))); break; }
    case 0xEC: load(Y, read(fetch16())); break;

    // Stores
    case 0xC4: store_dp(A); break;
    case 0xD8: store_dp(X); break;
    case 0xCB: store_dp(Y); break;
    case 0xC5: store_abs(A); break;
    case 0xC9: store_abs(X); break;
    case 0xCC: store_abs(Y); break;
    case 0xD4: store_dp_index(X, A); break;
    case 0xDB: store_dp_index(X, Y); break;
    case 0xD9: store_dp_index(Y, X); break;
    case 0xD5: store_abs_index(X, A); break;
    case 0xD6: store_abs_index(Y, A); break;
    case 0xC6: dummy_pc(); read(dp(X)); write(dp(X), A); break;  // MOV (X), A
    case 0xC7: {                                                 // MOV [dp+X], A
      const u8 d = fetch();
      idle();
      const u8 plo = read(dp(u8(d + X)));
      const u8 phi = read(dp(u8(d + X + 1)));
      const u16 a = u16(plo | phi << 8);
      read(a);
      write(a, A);
      break;
    }
    case 0xD7: {  // MOV [dp]+Y, A
      const u8 d = fetch();
      const u8 plo = read(dp(d));
      const u8 phi = read(dp(u8(d + 1)));
      idle();
      const u16 a = u16((plo | phi << 8) + Y);
      read(a);
      write(a, A);
      break;
    }
    case 0xAF: dummy_pc(); idle(); write(dp(X++), A); break;  // MOV (X)+, A
    case 0x8F: {                                               // MOV dp, #imm
      const u8 imm = fetch();
      const u16 a = dp(fetch());
      read(a);
      write(a, imm);
      break;
    }
    case 0xFA: {  // MOV dp, dp
      const u8 v = read(dp(fetch()));
      write(dp(fetch()), v);
      break;
    }

    // Register transfers
    case 0x5D: dummy_pc(); load(X, A); break;
    case 0x7D: dummy_pc(); load(A, X); break;
    case 0xDD: dummy_pc(); load(A, Y); break;
    case 0xFD: dummy_pc(); load(Y, A); break;
    case 0x9D: dummy_pc(); load(X, r_.sp); break;
    case 0xBD: dummy_pc(); r_.sp = X; break;

    // 16-bit
    case 0xBA: {  // MOVW YA, dp
      const u8 d = fetch();
      A = read(dp(d));
      idle();
      Y = read(dp(u8(d + 1)));
      set_flag(FlagZ, (A | Y) == 0);
      set_flag(FlagN, Y & 0x80);
      break;
    }
    case 0xDA: {  // MOVW dp, YA
      const u8 d = fetch();
      read(dp(d));
      write(dp(d), A);
      write(dp(u8(d + 1)), Y);
      break;
    }
    case 0x3A: case 0x1A: {  // INCW / DECW dp
      const u8 d = fetch();
      const u8 vlo = read(dp(d));
      const u16 w0 = vlo;
      // (the low byte is written back before the high byte is read)
      const u16 lo_result = u16(w0 + (op == 0x3A ? 1 : 0xFFFF));
      write(dp(d), u8(lo_result));
      const u8 vhi = read(dp(u8(d + 1)));
      const u16 w = u16((vhi << 8 | vlo) + (op == 0x3A ? 1 : -1));
      write(dp(u8(d + 1)), u8(w >> 8));
      set_flag(FlagZ, w == 0);
      set_flag(FlagN, w & 0x8000);
      break;
    }
    case 0x5A: {  // CMPW YA, dp
      const u8 d = fetch();
      const u8 vlo = read(dp(d));
      const u16 w = u16(vlo | read(dp(u8(d + 1))) << 8);
      const int r = int(Y << 8 | A) - int(w);
      set_flag(FlagC, r >= 0);
      set_flag(FlagZ, u16(r) == 0);
      set_flag(FlagN, r & 0x8000);
      break;
    }
    case 0x7A: case 0x9A: {  // ADDW / SUBW YA, dp
      const u8 d = fetch();
      const u8 vlo = read(dp(d));
      idle();
      const u8 vhi = read(dp(u8(d + 1)));
      if (op == 0x7A) {
        set_flag(FlagC, false);
        A = adc(A, vlo);
        Y = adc(Y, vhi);
      } else {
        set_flag(FlagC, true);
        A = adc(A, u8(~vlo));
        Y = adc(Y, u8(~vhi));
      }
      set_flag(FlagZ, (A | Y) == 0);
      break;
    }

    // Bit operations on memory
    case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA: {
      u16 a;
      int b;
      bit_operand(a, b);
      const bool bitv = read(a) >> b & 1;
      const bool c = r_.psw & FlagC;
      switch (op) {
        case 0x0A: idle(); set_flag(FlagC, c || bitv); break;    // OR1 C, m.b
        case 0x2A: idle(); set_flag(FlagC, c || !bitv); break;   // OR1 C, /m.b
        case 0x4A: set_flag(FlagC, c && bitv); break;            // AND1 C, m.b
        case 0x6A: set_flag(FlagC, c && !bitv); break;           // AND1 C, /m.b
        case 0x8A: idle(); set_flag(FlagC, c != bitv); break;    // EOR1 C, m.b
        default: set_flag(FlagC, bitv); break;                   // MOV1 C, m.b
      }
      break;
    }
    case 0xCA: {  // MOV1 m.b, C
      u16 a;
      int b;
      bit_operand(a, b);
      const u8 v = read(a);
      idle();
      write(a, (r_.psw & FlagC) ? u8(v | 1 << b) : u8(v & ~(1 << b)));
      break;
    }
    case 0xEA: {  // NOT1 m.b
      u16 a;
      int b;
      bit_operand(a, b);
      write(a, u8(read(a) ^ 1 << b));
      break;
    }

    // Flags
    case 0x20: dummy_pc(); set_flag(FlagP, false); break;  // CLRP
    case 0x40: dummy_pc(); set_flag(FlagP, true); break;   // SETP
    case 0x60: dummy_pc(); set_flag(FlagC, false); break;  // CLRC
    case 0x80: dummy_pc(); set_flag(FlagC, true); break;   // SETC
    case 0xE0: dummy_pc(); set_flag(FlagV | FlagH, false); break;  // CLRV
    case 0xED: dummy_pc(); idle(); r_.psw ^= FlagC; break;         // NOTC
    case 0xA0: dummy_pc(); idle(); set_flag(FlagI, true); break;   // EI
    case 0xC0: dummy_pc(); idle(); set_flag(FlagI, false); break;  // DI

    // Arithmetic on A / YA
    case 0xCF: {  // MUL YA
      dummy_pc();
      for (int i = 0; i < 7; ++i) idle();
      const u16 ya = u16(Y * A);
      A = u8(ya);
      Y = u8(ya >> 8);
      set_nz(Y);
      break;
    }
    case 0x9E: {  // DIV YA, X (with the chip's behaviour when the quotient overflows)
      dummy_pc();
      for (int i = 0; i < 10; ++i) idle();
      const u16 ya = u16(Y << 8 | A);
      set_flag(FlagH, (Y & 15) >= (X & 15));
      set_flag(FlagV, Y >= X);
      if (Y < (X << 1)) {
        A = u8(ya / X);
        Y = u8(ya % X);
      } else {
        A = u8(255 - (ya - (X << 9)) / (256 - X));
        Y = u8(X + (ya - (X << 9)) % (256 - X));
      }
      set_nz(A);
      break;
    }
    case 0x9F:  // XCN A
      dummy_pc();
      idle();
      idle();
      idle();
      A = u8(A >> 4 | A << 4);
      set_nz(A);
      break;
    case 0xDF:  // DAA
      dummy_pc();
      idle();
      if ((r_.psw & FlagC) || A > 0x99) {
        A = u8(A + 0x60);
        set_flag(FlagC, true);
      }
      if ((r_.psw & FlagH) || (A & 15) > 9) A = u8(A + 0x06);
      set_nz(A);
      break;
    case 0xBE:  // DAS
      dummy_pc();
      idle();
      if (!(r_.psw & FlagC) || A > 0x99) {
        A = u8(A - 0x60);
        set_flag(FlagC, false);
      }
      if (!(r_.psw & FlagH) || (A & 15) > 9) A = u8(A - 0x06);
      set_nz(A);
      break;

    case 0xEF: case 0xFF:  // SLEEP / STOP
      dummy_pc();
      idle();
      halted_ = true;
      break;

    default: break;  // (every opcode is handled above)
  }
}

void Spc700::serialize(Archive& ar) {
  ar.io(r_.pc);
  ar.io(r_.a);
  ar.io(r_.x);
  ar.io(r_.y);
  ar.io(r_.sp);
  ar.io(r_.psw);
  ar.io(halted_);
}

}  // namespace emu::snes
