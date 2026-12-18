// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Static description of all 256 opcodes of the 2A03 (a 6502 without decimal
// mode). Shared by the CPU (dispatch) and the trace logger (disassembly).
#include "common/types.h"

namespace emu::nes {

enum class Mode : u8 { Imp, Acc, Imm, Zp, Zpx, Zpy, Abs, Abx, Aby, Ind, Izx, Izy, Rel };

#define EMU_NES_OPS(X)                                                                     \
  X(ADC) X(AND) X(ASL) X(BCC) X(BCS) X(BEQ) X(BIT) X(BMI) X(BNE) X(BPL) X(BRK) X(BVC)     \
  X(BVS) X(CLC) X(CLD) X(CLI) X(CLV) X(CMP) X(CPX) X(CPY) X(DEC) X(DEX) X(DEY) X(EOR)     \
  X(INC) X(INX) X(INY) X(JMP) X(JSR) X(LDA) X(LDX) X(LDY) X(LSR) X(NOP) X(ORA) X(PHA)     \
  X(PHP) X(PLA) X(PLP) X(ROL) X(ROR) X(RTI) X(RTS) X(SBC) X(SEC) X(SED) X(SEI) X(STA)     \
  X(STX) X(STY) X(TAX) X(TAY) X(TSX) X(TXA) X(TXS) X(TYA)                                  \
  /* unofficial */                                                                         \
  X(ALR) X(ANC) X(ARR) X(AXS) X(DCP) X(ISB) X(KIL) X(LAS) X(LAX) X(LXA) X(RLA) X(RRA)     \
  X(SAX) X(SHA) X(SHX) X(SHY) X(SLO) X(SRE) X(TAS) X(XAA)

enum class Op : u8 {
#define X(name) name,
  EMU_NES_OPS(X)
#undef X
};

struct Instruction {
  Op op;
  Mode mode;
  bool unofficial;
};

extern const Instruction kInstructions[256];

const char* op_name(Op op);
int instruction_length(Mode mode);  // bytes, including the opcode

}  // namespace emu::nes
