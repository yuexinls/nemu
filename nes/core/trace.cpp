// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/trace.h"

#include <cstdarg>
#include <cstdio>

namespace emu::nes {

namespace {

std::string fmt(const char* format, ...) {
  char buf[128];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buf, sizeof buf, format, args);
  va_end(args);
  return buf;
}

// Nintendulator prints $FF for registers that cannot be read back
// ($2000-$5FFF); real hardware would show open bus. We copy the reference
// log's behavior so that the traces can be diffed byte for byte.
u8 trace_peek(const Bus& bus, u16 addr) {
  if (addr >= 0x2000 && addr < 0x6000) return 0xFF;
  return bus.peek(addr);
}

}  // namespace

std::string format_trace_line(const Cpu& cpu, const Bus& bus) {
  const Cpu::Registers& r = cpu.regs();
  const u8 opcode = bus.peek(r.pc);
  const Instruction& in = kInstructions[opcode];
  const int length = instruction_length(in.mode);
  const u8 b1 = length > 1 ? bus.peek(static_cast<u16>(r.pc + 1)) : 0;
  const u8 b2 = length > 2 ? bus.peek(static_cast<u16>(r.pc + 2)) : 0;
  const u16 abs = static_cast<u16>(b1 | (b2 << 8));

  std::string bytes = fmt("%02X", opcode);
  if (length > 1) bytes += fmt(" %02X", b1);
  if (length > 2) bytes += fmt(" %02X", b2);

  std::string operand;
  switch (in.mode) {
    case Mode::Imp:
      break;
    case Mode::Acc:
      operand = "A";
      break;
    case Mode::Imm:
      operand = fmt("#$%02X", b1);
      break;
    case Mode::Zp:
      operand = fmt("$%02X = %02X", b1, trace_peek(bus, b1));
      break;
    case Mode::Zpx: {
      const u8 ea = static_cast<u8>(b1 + r.x);
      operand = fmt("$%02X,X @ %02X = %02X", b1, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Zpy: {
      const u8 ea = static_cast<u8>(b1 + r.y);
      operand = fmt("$%02X,Y @ %02X = %02X", b1, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Abs:
      if (in.op == Op::JMP || in.op == Op::JSR)
        operand = fmt("$%04X", abs);
      else
        operand = fmt("$%04X = %02X", abs, trace_peek(bus, abs));
      break;
    case Mode::Abx: {
      const u16 ea = static_cast<u16>(abs + r.x);
      operand = fmt("$%04X,X @ %04X = %02X", abs, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Aby: {
      const u16 ea = static_cast<u16>(abs + r.y);
      operand = fmt("$%04X,Y @ %04X = %02X", abs, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Ind: {
      const u8 lo = bus.peek(abs);
      const u8 hi = bus.peek(static_cast<u16>((abs & 0xFF00) | ((abs + 1) & 0x00FF)));
      operand = fmt("($%04X) = %04X", abs, lo | (hi << 8));
      break;
    }
    case Mode::Izx: {
      const u8 zp = static_cast<u8>(b1 + r.x);
      const u8 lo = bus.peek(zp);
      const u8 hi = bus.peek(static_cast<u8>(zp + 1));
      const u16 ea = static_cast<u16>(lo | (hi << 8));
      operand = fmt("($%02X,X) @ %02X = %04X = %02X", b1, zp, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Izy: {
      const u8 lo = bus.peek(b1);
      const u8 hi = bus.peek(static_cast<u8>(b1 + 1));
      const u16 base = static_cast<u16>(lo | (hi << 8));
      const u16 ea = static_cast<u16>(base + r.y);
      operand = fmt("($%02X),Y = %04X @ %04X = %02X", b1, base, ea, trace_peek(bus, ea));
      break;
    }
    case Mode::Rel:
      operand = fmt("$%04X", static_cast<u16>(r.pc + 2 + static_cast<s8>(b1)));
      break;
  }

  std::string text = op_name(in.op);
  if (!operand.empty()) text += " " + operand;

  const unsigned scanline = static_cast<unsigned>(bus.ppu().scanline());
  const unsigned dot = static_cast<unsigned>(bus.ppu().dot());

  return fmt("%04X  %-8s %c%-32s", r.pc, bytes.c_str(), in.unofficial ? '*' : ' ', text.c_str()) +
         fmt("A:%02X X:%02X Y:%02X P:%02X SP:%02X PPU:%3u,%3u CYC:%llu", r.a, r.x, r.y, r.p, r.sp,
             scanline, dot, static_cast<unsigned long long>(bus.cycles()));
}

}  // namespace emu::nes
