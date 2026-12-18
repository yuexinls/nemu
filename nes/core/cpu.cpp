// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/cpu.h"

#include "nes/core/bus.h"

namespace emu::nes {

namespace {

constexpr u16 kNmiVector = 0xFFFA;
constexpr u16 kResetVector = 0xFFFC;
constexpr u16 kIrqVector = 0xFFFE;

constexpr u16 make16(u8 lo, u8 hi) { return static_cast<u16>(lo | (hi << 8)); }

}  // namespace

// ---------------------------------------------------------------------------
// Bus access: one call == one CPU cycle
// ---------------------------------------------------------------------------

void Cpu::begin_cycle(bool is_write) {
  // Capture what a poll *at the end of the previous cycle* would have seen.
  poll_nmi_ = nmi_latched_;
  poll_irq_ = bus_.irq_line() && !flag(FlagI);
  bus_.tick_begin(is_write);
}

void Cpu::end_cycle() {
  bus_.tick_end();
  // NMI is edge-triggered: latch the rising edge of the line.
  const bool nmi = bus_.nmi_line();
  if (nmi && !nmi_prev_) nmi_latched_ = true;
  nmi_prev_ = nmi;
}

u8 Cpu::read(u16 addr) {
  // DMA can only halt the CPU on a read cycle: writes run on, and the transfer
  // happens in front of the next read.
  if (!in_dma_ && dma_wanted()) run_dma(addr);
  begin_cycle(false);
  const u8 value = bus_.read(addr);
  end_cycle();
  return value;
}

void Cpu::write(u16 addr, u8 value) {
  begin_cycle(true);
  bus_.write(addr, value);
  end_cycle();
}

// ---------------------------------------------------------------------------
// Power-up, reset, interrupts
// ---------------------------------------------------------------------------

void Cpu::power_on() {
  r_ = Registers{};  // A=X=Y=0, SP=0 (becomes $FD after reset), P = I|U
  jammed_ = false;
  nmi_prev_ = bus_.nmi_line();
  nmi_latched_ = false;
  poll_nmi_ = poll_irq_ = false;
  interrupt_pending_ = false;
  reset_sequence();
}

void Cpu::reset() {
  jammed_ = false;
  nmi_prev_ = bus_.nmi_line();
  nmi_latched_ = false;
  poll_nmi_ = poll_irq_ = false;
  interrupt_pending_ = false;
  reset_sequence();
}

// 7 cycles: two dummy opcode fetches, three "pushes" that only read (so SP
// drops by 3 and nothing is written), then the vector fetch.
void Cpu::reset_sequence() {
  read(r_.pc);
  read(r_.pc);
  for (int i = 0; i < 3; ++i) {
    read(static_cast<u16>(0x100 | r_.sp));
    --r_.sp;
  }
  set_flag(FlagI, true);
  const u8 lo = read(kResetVector);
  const u8 hi = read(kResetVector + 1);
  r_.pc = make16(lo, hi);
}

// The DMA unit (nesdev wiki "DMA"). It halts the CPU on a read cycle; every
// cycle the CPU spends halted repeats that read, side effects included (the
// source of the "DPCM corrupts $2007/$4016 reads" bugs). The unit alternates
// get (read) and put (write) cycles; gets are the cycles that begin on an even
// CPU cycle count.
//   OAM DMA: halt, an alignment cycle if needed, then 256 get/put pairs:
//            513 or 514 cycles.
//   DMC:     halt, a dummy cycle, an alignment cycle if needed, then one get:
//            3 or 4 cycles. If it arrives while OAM DMA runs, the OAM cycles
//            stand in for its halt and dummy cycles, its get takes the place of
//            an OAM get, and OAM DMA needs one realignment cycle: usually +2.
bool Cpu::dma_wanted() const { return bus_.dma_pending() || bus_.apu().dmc_dma_request(); }

void Cpu::run_dma(u16 halted_addr) {
  in_dma_ = true;
  bool oam = bus_.dma_pending();
  const u16 page = oam ? static_cast<u16>(bus_.take_dma_page() << 8) : 0;
  unsigned oam_count = 0;  // get/put steps done (0-511)
  u8 oam_value = 0;
  bool dmc = false, dmc_halt = false, dmc_dummy = false;

  // One DMA-owned cycle. A DMC fetch requested since the last cycle starts its
  // halt/dummy sequence; each cycle the unit runs pays off one of those.
  auto cycle_bookkeeping = [&] {
    if (dmc_halt) dmc_halt = false;
    else if (dmc_dummy) dmc_dummy = false;
  };
  auto check_dmc = [&] {
    if (!dmc && bus_.apu().dmc_dma_request()) dmc = dmc_halt = dmc_dummy = true;
  };

  // The halt cycle: the CPU's own read, repeated (its result is discarded).
  check_dmc();
  read(halted_addr);
  dmc_halt = false;

  for (;;) {
    check_dmc();
    if (!dmc && !oam) break;
    const bool get = (bus_.cycles() & 1) == 0;
    if (get && dmc && !dmc_halt && !dmc_dummy) {
      cycle_bookkeeping();
      begin_cycle(false);
      const u8 v = bus_.read(bus_.apu().dmc_dma_address());
      end_cycle();
      bus_.apu().dmc_dma_complete(v);
      dmc = false;
    } else if (get && oam && (oam_count & 1) == 0) {
      cycle_bookkeeping();
      oam_value = read(static_cast<u16>(page | (oam_count >> 1)));
      ++oam_count;
    } else if (!get && oam && (oam_count & 1) == 1) {
      cycle_bookkeeping();
      write(0x2004, oam_value);
      if (++oam_count == 512) oam = false;
    } else {
      cycle_bookkeeping();  // halt/dummy/alignment: the halted read again
      read(halted_addr);
    }
  }
  in_dma_ = false;
}

void Cpu::hardware_interrupt() {
  read(r_.pc);  // two dummy opcode fetches; PC is not advanced
  read(r_.pc);
  interrupt_tail(false);
}

// Shared by NMI, IRQ and BRK (cycles 3-7 of the 7-cycle sequence).
void Cpu::interrupt_tail(bool brk) {
  push(static_cast<u8>(r_.pc >> 8));
  push(static_cast<u8>(r_.pc & 0xFF));

  // The vector is chosen after the PC pushes but before the status push, so an
  // NMI that arrived during an IRQ or BRK sequence up to that point hijacks it.
  // (Window verified against blargg 2-nmi_and_brk.)
  u16 vector = kIrqVector;
  if (nmi_latched_) {
    nmi_latched_ = false;
    vector = kNmiVector;
  }
  push(static_cast<u8>((r_.p & ~FlagB) | FlagU | (brk ? FlagB : 0)));
  set_flag(FlagI, true);

  const u8 lo = read(vector);
  const u8 hi = read(static_cast<u16>(vector + 1));
  r_.pc = make16(lo, hi);
}

void Cpu::step() {
  if (jammed_) {
    tick();  // the CPU is stuck, but time still passes
    return;
  }
  // A $4014 write halts the CPU at its next read: the opcode fetch below, or
  // the first cycle of an interrupt sequence. The interrupt decision for the
  // writing instruction was already made (interrupt_pending_), so the DMA runs
  // first and the interrupt, if any, is taken right after it.
  if (interrupt_pending_) {
    interrupt_pending_ = false;
    hardware_interrupt();
    return;
  }
  const u8 opcode = read(r_.pc++);
  execute(opcode);
  interrupt_pending_ = poll_nmi_ || poll_irq_;
}

// ---------------------------------------------------------------------------
// ALU helpers
// ---------------------------------------------------------------------------

void Cpu::set_nz(u8 v) {
  r_.p = static_cast<u8>((r_.p & ~(FlagN | FlagZ)) | (v & 0x80) | (v == 0 ? FlagZ : 0));
}

void Cpu::adc(u8 v) {
  const unsigned sum = r_.a + v + (r_.p & FlagC);
  const u8 result = static_cast<u8>(sum);
  set_flag(FlagC, sum > 0xFF);
  set_flag(FlagV, ((~(r_.a ^ v)) & (r_.a ^ result) & 0x80) != 0);
  r_.a = result;
  set_nz(result);
}

void Cpu::cmp(u8 reg, u8 v) {
  set_flag(FlagC, reg >= v);
  set_nz(static_cast<u8>(reg - v));
}

u8 Cpu::asl(u8 v) {
  set_flag(FlagC, (v & 0x80) != 0);
  v = static_cast<u8>(v << 1);
  set_nz(v);
  return v;
}

u8 Cpu::lsr(u8 v) {
  set_flag(FlagC, (v & 0x01) != 0);
  v >>= 1;
  set_nz(v);
  return v;
}

u8 Cpu::rol(u8 v) {
  const u8 carry_in = r_.p & FlagC;
  set_flag(FlagC, (v & 0x80) != 0);
  v = static_cast<u8>((v << 1) | carry_in);
  set_nz(v);
  return v;
}

u8 Cpu::ror(u8 v) {
  const u8 carry_in = static_cast<u8>((r_.p & FlagC) << 7);
  set_flag(FlagC, (v & 0x01) != 0);
  v = static_cast<u8>((v >> 1) | carry_in);
  set_nz(v);
  return v;
}

// ---------------------------------------------------------------------------
// Instruction execution
// ---------------------------------------------------------------------------

namespace {

enum class Class { Read, Write, Rmw };

Class classify(Op op) {
  switch (op) {
    case Op::STA: case Op::STX: case Op::STY: case Op::SAX:
    case Op::SHA: case Op::SHX: case Op::SHY: case Op::TAS:
      return Class::Write;
    case Op::ASL: case Op::LSR: case Op::ROL: case Op::ROR: case Op::INC: case Op::DEC:
    case Op::SLO: case Op::SRE: case Op::RLA: case Op::RRA: case Op::DCP: case Op::ISB:
      return Class::Rmw;
    default:
      return Class::Read;
  }
}

bool is_unstable_store(Op op) {
  return op == Op::SHA || op == Op::SHX || op == Op::SHY || op == Op::TAS;
}

}  // namespace

// Indexed addressing: add the index to the base, and perform the dummy read
// at the not-yet-corrected address. Reads skip the dummy unless the page
// boundary was crossed; writes and read-modify-writes always pay for it.
u16 Cpu::finish_indexed(u16 base, u8 index, Access access) {
  const u16 addr = static_cast<u16>(base + index);
  const bool crossed = ((base ^ addr) & 0xFF00) != 0;
  if (access != Access::Read || crossed) read(static_cast<u16>((base & 0xFF00) | (addr & 0x00FF)));
  last_base_hi_ = static_cast<u8>(base >> 8);
  last_crossed_ = crossed;
  return addr;
}

u16 Cpu::resolve(Mode mode, Access access) {
  switch (mode) {
    case Mode::Zp:
      return read(r_.pc++);
    case Mode::Zpx: {
      const u8 zp = read(r_.pc++);
      read(zp);  // dummy read before the index is added
      return static_cast<u8>(zp + r_.x);
    }
    case Mode::Zpy: {
      const u8 zp = read(r_.pc++);
      read(zp);
      return static_cast<u8>(zp + r_.y);
    }
    case Mode::Abs: {
      const u8 lo = read(r_.pc++);
      const u8 hi = read(r_.pc++);
      return make16(lo, hi);
    }
    case Mode::Abx: {
      const u8 lo = read(r_.pc++);
      const u8 hi = read(r_.pc++);
      return finish_indexed(make16(lo, hi), r_.x, access);
    }
    case Mode::Aby: {
      const u8 lo = read(r_.pc++);
      const u8 hi = read(r_.pc++);
      return finish_indexed(make16(lo, hi), r_.y, access);
    }
    case Mode::Izx: {
      u8 zp = read(r_.pc++);
      read(zp);
      zp = static_cast<u8>(zp + r_.x);
      const u8 lo = read(zp);
      const u8 hi = read(static_cast<u8>(zp + 1));
      return make16(lo, hi);
    }
    case Mode::Izy: {
      const u8 zp = read(r_.pc++);
      const u8 lo = read(zp);
      const u8 hi = read(static_cast<u8>(zp + 1));
      return finish_indexed(make16(lo, hi), r_.y, access);
    }
    default:
      return 0;  // Imp/Acc/Imm/Ind/Rel are handled by their instructions
  }
}

void Cpu::branch(bool taken) {
  const s8 offset = static_cast<s8>(read(r_.pc++));
  // poll_* now holds what the end of cycle 1 saw (the 2-cycle, not-taken poll).
  const bool early_nmi = poll_nmi_, early_irq = poll_irq_;
  if (!taken) return;
  read(r_.pc);  // dummy read of the next opcode
  const u16 target = static_cast<u16>(r_.pc + offset);
  if (((target ^ r_.pc) & 0xFF00) != 0) {
    read(static_cast<u16>((r_.pc & 0xFF00) | (target & 0x00FF)));  // fix-up cycle
  } else {
    // A taken branch that stays in its page does not poll at the end of its
    // second cycle: the poll made one cycle earlier stands. An interrupt that
    // only becomes visible in cycle 2 therefore waits for one more
    // instruction (blargg 5-branch_delays_irq).
    poll_nmi_ = early_nmi;
    poll_irq_ = early_irq;
  }
  r_.pc = target;
}

void Cpu::apply_read(Op op, u8 v) {
  switch (op) {
    case Op::ORA: r_.a |= v; set_nz(r_.a); break;
    case Op::AND: r_.a &= v; set_nz(r_.a); break;
    case Op::EOR: r_.a ^= v; set_nz(r_.a); break;
    case Op::ADC: adc(v); break;
    case Op::SBC: sbc(v); break;
    case Op::CMP: cmp(r_.a, v); break;
    case Op::CPX: cmp(r_.x, v); break;
    case Op::CPY: cmp(r_.y, v); break;
    case Op::LDA: r_.a = v; set_nz(v); break;
    case Op::LDX: r_.x = v; set_nz(v); break;
    case Op::LDY: r_.y = v; set_nz(v); break;
    case Op::BIT:
      set_flag(FlagZ, (r_.a & v) == 0);
      set_flag(FlagN, (v & 0x80) != 0);
      set_flag(FlagV, (v & 0x40) != 0);
      break;
    case Op::NOP: break;

    // --- unofficial ---
    case Op::LAX: r_.a = r_.x = v; set_nz(v); break;
    case Op::ANC:
      r_.a &= v;
      set_nz(r_.a);
      set_flag(FlagC, (r_.a & 0x80) != 0);
      break;
    case Op::ALR: r_.a = lsr(static_cast<u8>(r_.a & v)); break;
    case Op::ARR:
      r_.a &= v;
      r_.a = static_cast<u8>((r_.a >> 1) | ((r_.p & FlagC) << 7));
      set_nz(r_.a);
      set_flag(FlagC, (r_.a & 0x40) != 0);
      set_flag(FlagV, (((r_.a >> 6) ^ (r_.a >> 5)) & 1) != 0);
      break;
    case Op::AXS: {
      const u8 t = r_.a & r_.x;
      set_flag(FlagC, t >= v);
      r_.x = static_cast<u8>(t - v);
      set_nz(r_.x);
      break;
    }
    case Op::XAA: r_.a = r_.x & v; set_nz(r_.a); break;  // unstable; "magic" = $FF
    case Op::LXA: r_.a = r_.x = v; set_nz(v); break;     // unstable; "magic" = $FF
    case Op::LAS:
      r_.a = r_.x = r_.sp = static_cast<u8>(v & r_.sp);
      set_nz(r_.a);
      break;
    default: break;
  }
}

u8 Cpu::rmw_op(Op op, u8 v) {
  switch (op) {
    case Op::ASL: return asl(v);
    case Op::LSR: return lsr(v);
    case Op::ROL: return rol(v);
    case Op::ROR: return ror(v);
    case Op::INC: v = static_cast<u8>(v + 1); set_nz(v); return v;
    case Op::DEC: v = static_cast<u8>(v - 1); set_nz(v); return v;
    // --- unofficial: a shift/inc/dec fused with an ALU op on A ---
    case Op::SLO: v = asl(v); r_.a |= v; set_nz(r_.a); return v;
    case Op::SRE: v = lsr(v); r_.a ^= v; set_nz(r_.a); return v;
    case Op::RLA: v = rol(v); r_.a &= v; set_nz(r_.a); return v;
    case Op::RRA: v = ror(v); adc(v); return v;
    case Op::DCP: v = static_cast<u8>(v - 1); cmp(r_.a, v); return v;
    case Op::ISB: v = static_cast<u8>(v + 1); sbc(v); return v;
    default: return v;
  }
}

void Cpu::implied_op(Op op) {
  switch (op) {
    case Op::CLC: set_flag(FlagC, false); break;
    case Op::SEC: set_flag(FlagC, true); break;
    case Op::CLI: set_flag(FlagI, false); break;
    case Op::SEI: set_flag(FlagI, true); break;
    case Op::CLD: set_flag(FlagD, false); break;
    case Op::SED: set_flag(FlagD, true); break;  // flag exists, but has no effect on the 2A03
    case Op::CLV: set_flag(FlagV, false); break;
    case Op::TAX: r_.x = r_.a; set_nz(r_.x); break;
    case Op::TAY: r_.y = r_.a; set_nz(r_.y); break;
    case Op::TXA: r_.a = r_.x; set_nz(r_.a); break;
    case Op::TYA: r_.a = r_.y; set_nz(r_.a); break;
    case Op::TSX: r_.x = r_.sp; set_nz(r_.x); break;
    case Op::TXS: r_.sp = r_.x; break;
    case Op::INX: r_.x = static_cast<u8>(r_.x + 1); set_nz(r_.x); break;
    case Op::INY: r_.y = static_cast<u8>(r_.y + 1); set_nz(r_.y); break;
    case Op::DEX: r_.x = static_cast<u8>(r_.x - 1); set_nz(r_.x); break;
    case Op::DEY: r_.y = static_cast<u8>(r_.y - 1); set_nz(r_.y); break;
    default: break;  // NOP
  }
}

// SHA/SHX/SHY/TAS store `reg & (high byte of base address + 1)`. When indexing
// crosses a page, the high byte of the target address is replaced by that
// value too. Behavior is chip-dependent; this is the commonly emulated form.
void Cpu::store_unstable(Op op, u16 addr) {
  const u8 h1 = static_cast<u8>(last_base_hi_ + 1);
  u8 value = 0;
  switch (op) {
    case Op::SHA: value = r_.a & r_.x & h1; break;
    case Op::SHX: value = r_.x & h1; break;
    case Op::SHY: value = r_.y & h1; break;
    default:  // TAS
      r_.sp = r_.a & r_.x;
      value = r_.sp & h1;
      break;
  }
  if (last_crossed_) addr = make16(static_cast<u8>(addr & 0xFF), value);
  write(addr, value);
}

void Cpu::execute(u8 opcode) {
  const Instruction& in = kInstructions[opcode];

  // Instructions with their own bus sequence.
  switch (in.op) {
    case Op::BRK:
      read(r_.pc++);  // padding byte after BRK
      interrupt_tail(true);
      poll_nmi_ = poll_irq_ = false;  // the handler's first instruction always runs
      return;
    case Op::JSR: {
      const u8 lo = read(r_.pc++);
      read(static_cast<u16>(0x100 | r_.sp));  // internal operation
      push(static_cast<u8>(r_.pc >> 8));
      push(static_cast<u8>(r_.pc & 0xFF));
      const u8 hi = read(r_.pc);
      r_.pc = make16(lo, hi);
      return;
    }
    case Op::RTS: {
      read(r_.pc);
      read(static_cast<u16>(0x100 | r_.sp));
      const u8 lo = pull();
      const u8 hi = pull();
      r_.pc = make16(lo, hi);
      read(r_.pc++);
      return;
    }
    case Op::RTI: {
      read(r_.pc);
      read(static_cast<u16>(0x100 | r_.sp));
      r_.p = static_cast<u8>((pull() & ~FlagB) | FlagU);
      const u8 lo = pull();
      const u8 hi = pull();
      r_.pc = make16(lo, hi);
      return;
    }
    case Op::JMP:
      if (in.mode == Mode::Abs) {
        const u8 lo = read(r_.pc++);
        const u8 hi = read(r_.pc);
        r_.pc = make16(lo, hi);
      } else {  // ($xxxx): the pointer's high byte never carries (6502 bug)
        const u8 plo = read(r_.pc++);
        const u8 phi = read(r_.pc++);
        const u16 ptr = make16(plo, phi);
        const u8 lo = read(ptr);
        const u8 hi = read(static_cast<u16>((ptr & 0xFF00) | ((ptr + 1) & 0x00FF)));
        r_.pc = make16(lo, hi);
      }
      return;
    case Op::PHA:
      read(r_.pc);
      push(r_.a);
      return;
    case Op::PHP:
      read(r_.pc);
      push(static_cast<u8>(r_.p | FlagB | FlagU));
      return;
    case Op::PLA:
      read(r_.pc);
      read(static_cast<u16>(0x100 | r_.sp));
      r_.a = pull();
      set_nz(r_.a);
      return;
    case Op::PLP:
      read(r_.pc);
      read(static_cast<u16>(0x100 | r_.sp));
      r_.p = static_cast<u8>((pull() & ~FlagB) | FlagU);
      return;
    case Op::BPL: branch(!flag(FlagN)); return;
    case Op::BMI: branch(flag(FlagN)); return;
    case Op::BVC: branch(!flag(FlagV)); return;
    case Op::BVS: branch(flag(FlagV)); return;
    case Op::BCC: branch(!flag(FlagC)); return;
    case Op::BCS: branch(flag(FlagC)); return;
    case Op::BNE: branch(!flag(FlagZ)); return;
    case Op::BEQ: branch(flag(FlagZ)); return;
    case Op::KIL:
      jammed_ = true;
      return;
    default:
      break;
  }

  // Operand-less and immediate forms.
  switch (in.mode) {
    case Mode::Imp:
      read(r_.pc);  // dummy read of the next byte
      implied_op(in.op);
      return;
    case Mode::Acc:
      read(r_.pc);
      r_.a = rmw_op(in.op, r_.a);
      return;
    case Mode::Imm:
      apply_read(in.op, read(r_.pc++));
      return;
    default:
      break;
  }

  // Everything else touches memory: resolve the address, then act on it.
  const Class cls = classify(in.op);
  const Access access = cls == Class::Read ? Access::Read
                        : cls == Class::Write ? Access::Write
                                              : Access::Rmw;
  const u16 addr = resolve(in.mode, access);
  switch (cls) {
    case Class::Read:
      apply_read(in.op, read(addr));
      break;
    case Class::Write:
      if (is_unstable_store(in.op)) {
        store_unstable(in.op, addr);
      } else {
        u8 value = r_.a;
        if (in.op == Op::STX) value = r_.x;
        else if (in.op == Op::STY) value = r_.y;
        else if (in.op == Op::SAX) value = r_.a & r_.x;
        write(addr, value);
      }
      break;
    case Class::Rmw: {
      const u8 old_value = read(addr);
      write(addr, old_value);  // the 6502 writes the unmodified value back first
      write(addr, rmw_op(in.op, old_value));
      break;
    }
  }
}

void Cpu::serialize(Archive& ar) {
  ar.io(r_);
  ar.io(jammed_);
  ar.io(nmi_prev_);
  ar.io(nmi_latched_);
  ar.io(poll_nmi_);
  ar.io(poll_irq_);
  ar.io(interrupt_pending_);
  ar.io(last_base_hi_);
  ar.io(last_crossed_);
}

}  // namespace emu::nes
