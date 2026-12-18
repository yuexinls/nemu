// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/instructions.h"

namespace emu::nes {

#define O(op, mode) {Op::op, Mode::mode, false}
#define U(op, mode) {Op::op, Mode::mode, true}

// clang-format off
const Instruction kInstructions[256] = {
  /* 00 */ O(BRK,Imp), O(ORA,Izx), U(KIL,Imp), U(SLO,Izx), U(NOP,Zp ), O(ORA,Zp ), O(ASL,Zp ), U(SLO,Zp ), O(PHP,Imp), O(ORA,Imm), O(ASL,Acc), U(ANC,Imm), U(NOP,Abs), O(ORA,Abs), O(ASL,Abs), U(SLO,Abs),
  /* 10 */ O(BPL,Rel), O(ORA,Izy), U(KIL,Imp), U(SLO,Izy), U(NOP,Zpx), O(ORA,Zpx), O(ASL,Zpx), U(SLO,Zpx), O(CLC,Imp), O(ORA,Aby), U(NOP,Imp), U(SLO,Aby), U(NOP,Abx), O(ORA,Abx), O(ASL,Abx), U(SLO,Abx),
  /* 20 */ O(JSR,Abs), O(AND,Izx), U(KIL,Imp), U(RLA,Izx), O(BIT,Zp ), O(AND,Zp ), O(ROL,Zp ), U(RLA,Zp ), O(PLP,Imp), O(AND,Imm), O(ROL,Acc), U(ANC,Imm), O(BIT,Abs), O(AND,Abs), O(ROL,Abs), U(RLA,Abs),
  /* 30 */ O(BMI,Rel), O(AND,Izy), U(KIL,Imp), U(RLA,Izy), U(NOP,Zpx), O(AND,Zpx), O(ROL,Zpx), U(RLA,Zpx), O(SEC,Imp), O(AND,Aby), U(NOP,Imp), U(RLA,Aby), U(NOP,Abx), O(AND,Abx), O(ROL,Abx), U(RLA,Abx),
  /* 40 */ O(RTI,Imp), O(EOR,Izx), U(KIL,Imp), U(SRE,Izx), U(NOP,Zp ), O(EOR,Zp ), O(LSR,Zp ), U(SRE,Zp ), O(PHA,Imp), O(EOR,Imm), O(LSR,Acc), U(ALR,Imm), O(JMP,Abs), O(EOR,Abs), O(LSR,Abs), U(SRE,Abs),
  /* 50 */ O(BVC,Rel), O(EOR,Izy), U(KIL,Imp), U(SRE,Izy), U(NOP,Zpx), O(EOR,Zpx), O(LSR,Zpx), U(SRE,Zpx), O(CLI,Imp), O(EOR,Aby), U(NOP,Imp), U(SRE,Aby), U(NOP,Abx), O(EOR,Abx), O(LSR,Abx), U(SRE,Abx),
  /* 60 */ O(RTS,Imp), O(ADC,Izx), U(KIL,Imp), U(RRA,Izx), U(NOP,Zp ), O(ADC,Zp ), O(ROR,Zp ), U(RRA,Zp ), O(PLA,Imp), O(ADC,Imm), O(ROR,Acc), U(ARR,Imm), O(JMP,Ind), O(ADC,Abs), O(ROR,Abs), U(RRA,Abs),
  /* 70 */ O(BVS,Rel), O(ADC,Izy), U(KIL,Imp), U(RRA,Izy), U(NOP,Zpx), O(ADC,Zpx), O(ROR,Zpx), U(RRA,Zpx), O(SEI,Imp), O(ADC,Aby), U(NOP,Imp), U(RRA,Aby), U(NOP,Abx), O(ADC,Abx), O(ROR,Abx), U(RRA,Abx),
  /* 80 */ U(NOP,Imm), O(STA,Izx), U(NOP,Imm), U(SAX,Izx), O(STY,Zp ), O(STA,Zp ), O(STX,Zp ), U(SAX,Zp ), O(DEY,Imp), U(NOP,Imm), O(TXA,Imp), U(XAA,Imm), O(STY,Abs), O(STA,Abs), O(STX,Abs), U(SAX,Abs),
  /* 90 */ O(BCC,Rel), O(STA,Izy), U(KIL,Imp), U(SHA,Izy), O(STY,Zpx), O(STA,Zpx), O(STX,Zpy), U(SAX,Zpy), O(TYA,Imp), O(STA,Aby), O(TXS,Imp), U(TAS,Aby), U(SHY,Abx), O(STA,Abx), U(SHX,Aby), U(SHA,Aby),
  /* A0 */ O(LDY,Imm), O(LDA,Izx), O(LDX,Imm), U(LAX,Izx), O(LDY,Zp ), O(LDA,Zp ), O(LDX,Zp ), U(LAX,Zp ), O(TAY,Imp), O(LDA,Imm), O(TAX,Imp), U(LXA,Imm), O(LDY,Abs), O(LDA,Abs), O(LDX,Abs), U(LAX,Abs),
  /* B0 */ O(BCS,Rel), O(LDA,Izy), U(KIL,Imp), U(LAX,Izy), O(LDY,Zpx), O(LDA,Zpx), O(LDX,Zpy), U(LAX,Zpy), O(CLV,Imp), O(LDA,Aby), O(TSX,Imp), U(LAS,Aby), O(LDY,Abx), O(LDA,Abx), O(LDX,Aby), U(LAX,Aby),
  /* C0 */ O(CPY,Imm), O(CMP,Izx), U(NOP,Imm), U(DCP,Izx), O(CPY,Zp ), O(CMP,Zp ), O(DEC,Zp ), U(DCP,Zp ), O(INY,Imp), O(CMP,Imm), O(DEX,Imp), U(AXS,Imm), O(CPY,Abs), O(CMP,Abs), O(DEC,Abs), U(DCP,Abs),
  /* D0 */ O(BNE,Rel), O(CMP,Izy), U(KIL,Imp), U(DCP,Izy), U(NOP,Zpx), O(CMP,Zpx), O(DEC,Zpx), U(DCP,Zpx), O(CLD,Imp), O(CMP,Aby), U(NOP,Imp), U(DCP,Aby), U(NOP,Abx), O(CMP,Abx), O(DEC,Abx), U(DCP,Abx),
  /* E0 */ O(CPX,Imm), O(SBC,Izx), U(NOP,Imm), U(ISB,Izx), O(CPX,Zp ), O(SBC,Zp ), O(INC,Zp ), U(ISB,Zp ), O(INX,Imp), O(SBC,Imm), O(NOP,Imp), U(SBC,Imm), O(CPX,Abs), O(SBC,Abs), O(INC,Abs), U(ISB,Abs),
  /* F0 */ O(BEQ,Rel), O(SBC,Izy), U(KIL,Imp), U(ISB,Izy), U(NOP,Zpx), O(SBC,Zpx), O(INC,Zpx), U(ISB,Zpx), O(SED,Imp), O(SBC,Aby), U(NOP,Imp), U(ISB,Aby), U(NOP,Abx), O(SBC,Abx), O(INC,Abx), U(ISB,Abx),
};
// clang-format on

#undef O
#undef U

const char* op_name(Op op) {
  static const char* const kNames[] = {
#define X(name) #name,
      EMU_NES_OPS(X)
#undef X
  };
  return kNames[static_cast<unsigned>(op)];
}

int instruction_length(Mode mode) {
  switch (mode) {
    case Mode::Imp:
    case Mode::Acc:
      return 1;
    case Mode::Imm:
    case Mode::Zp:
    case Mode::Zpx:
    case Mode::Zpy:
    case Mode::Izx:
    case Mode::Izy:
    case Mode::Rel:
      return 2;
    default:
      return 3;
  }
}

}  // namespace emu::nes
