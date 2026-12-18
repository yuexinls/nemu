// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/cx4.h"

namespace emu::snes {

namespace {
constexpr u64 kMaster = 21477272;  // (NTSC master clock; the CX4's own crystal is 20 MHz)
constexpr u64 kChip = 20000000;
constexpr u32 kShifts[4] = {0, 1, 8, 16};
constexpr u32 kMask24 = 0xFFFFFF;
}  // namespace

void Cx4::set_data_rom(const std::vector<u8>& f) {
  data_rom_loaded_ = f.size() >= 3072;
  for (size_t n = 0; n < 1024; ++n)
    data_rom_[n] = 3 * n + 2 < f.size() ? u32(f[3 * n] | f[3 * n + 1] << 8 | f[3 * n + 2] << 16) : 0;
}

void Cx4::power() {
  reset();
  data_ram_.fill(0);
  clock_ = 0;
  fraction_ = 0;
}

void Cx4::reset() {
  r_ = Registers{};
  io_ = Io{};
  for (u32& s : stack_) s = 0;
  irq_line_ = false;
}

// --- the chip's bus ------------------------------------------------------------

u32 Cx4::wait(u32 address) const {
  if (is_rom(address)) return 1u + io_.wait_rom;
  if (is_ram(address)) return 1u + io_.wait_ram;
  return 0;
}

// $6000-$7FFF of $00-$3F/$80-$BF: the data RAM at $x000-$xBFF (so twice),
// the I/O at $xC00-$xFFF (so at $6C00 and $7C00).
u8 Cx4::bus_read(u32 address) {
  address &= 0xFFFFFF;
  if (is_rom(address)) {  // LoROM
    if (rom_.empty()) return 0;
    const u32 linear = ((address & 0x3F0000) >> 1 | (address & 0x7FFF)) & 0x1FFFFF;
    return rom_[linear % rom_.size()];
  }
  if (is_ram(address)) {
    if (ram_.empty()) return 0;
    return ram_[((address & 0x070000) >> 1 | (address & 0x7FFF)) % ram_.size()];
  }
  if ((address & 0x40E000) == 0x006000) {
    if ((address & 0xC00) == 0xC00) return io_read(u16(address));
    return data_ram_[address & 0xFFF];
  }
  return 0;
}

void Cx4::bus_write(u32 address, u8 data) {
  address &= 0xFFFFFF;
  if (is_ram(address)) {
    if (!ram_.empty()) ram_[((address & 0x070000) >> 1 | (address & 0x7FFF)) % ram_.size()] = data;
    return;
  }
  if ((address & 0x40E000) == 0x006000) {
    if ((address & 0xC00) == 0xC00) io_write(u16(address), data);
    else data_ram_[address & 0xFFF] = data;
  }
}

// --- the SNES's side -------------------------------------------------------------

u8 Cx4::read(u16 a, u8 open_bus) {
  (void)open_bus;
  if ((a & 0xC00) == 0xC00) return io_read(a);
  return data_ram_[a & 0xFFF];
}

void Cx4::write(u16 a, u8 data) {
  if ((a & 0xC00) == 0xC00) io_write(a, data);
  else data_ram_[a & 0xFFF] = data;
}

u8 Cx4::blocked_rom_read(u32 addr, u8 open_bus) {
  if ((addr & 0x40FFC0) == 0x00FFC0) return io_read(u16(0x7F40 | (addr & 0x3F)));
  return open_bus;
}

namespace {
u8 byte_of(u32 v, int n) { return u8(v >> (8 * n)); }
u32 set_byte(u32 v, int n, u8 b) { return (v & ~(0xFFu << (8 * n))) | u32(b) << (8 * n); }
}  // namespace

u8 Cx4::io_read(u16 a) {
  a = u16(0x7C00 | (a & 0x3FF));
  switch (a) {
    case 0x7F40: return byte_of(io_.dma.source, 0);
    case 0x7F41: return byte_of(io_.dma.source, 1);
    case 0x7F42: return byte_of(io_.dma.source, 2);
    case 0x7F43: return byte_of(io_.dma.length, 0);
    case 0x7F44: return byte_of(io_.dma.length, 1);
    case 0x7F45: return byte_of(io_.dma.target, 0);
    case 0x7F46: return byte_of(io_.dma.target, 1);
    case 0x7F47: return byte_of(io_.dma.target, 2);
    case 0x7F48: return io_.cache.page;
    case 0x7F49: return byte_of(io_.cache.base, 0);
    case 0x7F4A: return byte_of(io_.cache.base, 1);
    case 0x7F4B: return byte_of(io_.cache.base, 2);
    case 0x7F4C: return u8(io_.cache.lock[0] | io_.cache.lock[1] << 1);
    case 0x7F4D: return byte_of(io_.cache.pb, 0);
    case 0x7F4E: return byte_of(io_.cache.pb, 1);
    case 0x7F4F: return io_.cache.pc;
    case 0x7F50: return u8(io_.wait_ram | io_.wait_rom << 4);
    case 0x7F51: return io_.irq;
    case 0x7F52: return io_.rom;
    case 0x7F53: case 0x7F54: case 0x7F55: case 0x7F56: case 0x7F57:
    case 0x7F59: case 0x7F5B: case 0x7F5C: case 0x7F5D: case 0x7F5E: case 0x7F5F:  // (not $7F58/$7F5A)
      return u8(io_.suspend.enable | r_.i << 1 | running() << 6 | busy() << 7);  // status
    default: break;
  }
  if (a >= 0x7F60 && a <= 0x7F7F) return io_.vector[a & 0x1F];
  if ((a >= 0x7F80 && a <= 0x7FAF) || (a >= 0x7FC0 && a <= 0x7FEF)) {
    const u32 n = a & 0x3F;
    return byte_of(r_.gpr[n / 3], int(n % 3));
  }
  return 0x00;
}

void Cx4::io_write(u16 a, u8 data) {
  a = u16(0x7C00 | (a & 0x3FF));
  switch (a) {
    case 0x7F40: io_.dma.source = set_byte(io_.dma.source, 0, data); return;
    case 0x7F41: io_.dma.source = set_byte(io_.dma.source, 1, data); return;
    case 0x7F42: io_.dma.source = set_byte(io_.dma.source, 2, data); return;
    case 0x7F43: io_.dma.length = u16(set_byte(io_.dma.length, 0, data)); return;
    case 0x7F44: io_.dma.length = u16(set_byte(io_.dma.length, 1, data)); return;
    case 0x7F45: io_.dma.target = set_byte(io_.dma.target, 0, data); return;
    case 0x7F46: io_.dma.target = set_byte(io_.dma.target, 1, data); return;
    case 0x7F47:
      io_.dma.target = set_byte(io_.dma.target, 2, data);
      if (io_.halt) io_.dma.enable = true;  // (starts a DMA)
      return;
    case 0x7F48:  // loads a cache page (from the start bank) while halted
      io_.cache.page = data & 1;
      if (io_.halt) {
        r_.pb = io_.cache.pb;
        io_.cache.preload = true;
        io_.cache.enable = true;
      }
      return;
    case 0x7F49: io_.cache.base = set_byte(io_.cache.base, 0, data); return;
    case 0x7F4A: io_.cache.base = set_byte(io_.cache.base, 1, data); return;
    case 0x7F4B: io_.cache.base = set_byte(io_.cache.base, 2, data); return;
    case 0x7F4C:
      io_.cache.lock[0] = data & 1;
      io_.cache.lock[1] = data & 2;
      return;
    case 0x7F4D: io_.cache.pb = u16(set_byte(io_.cache.pb, 0, data)); return;
    case 0x7F4E: io_.cache.pb = u16(set_byte(io_.cache.pb, 1, data & 0x7F)); return;
    case 0x7F4F:  // the start address: runs from there
      io_.cache.pc = data;
      if (io_.halt) {
        io_.halt = false;
        r_.pb = io_.cache.pb;
        r_.pc = io_.cache.pc;
      }
      return;
    case 0x7F50:
      io_.wait_ram = data & 7;
      io_.wait_rom = (data >> 4) & 7;
      return;
    case 0x7F51:
      io_.irq = data & 1;  // (1: no IRQ at HALT; and the line cleared)
      if (io_.irq) r_.i = irq_line_ = false;
      return;
    case 0x7F52: io_.rom = data & 1; return;
    case 0x7F53:
      io_.lock = false;
      io_.halt = true;
      return;
    case 0x7F55: io_.suspend = {true, 0}; return;  // (indefinitely)
    case 0x7F56: io_.suspend = {true, 32}; return;
    case 0x7F57: io_.suspend = {true, 64}; return;
    case 0x7F58: io_.suspend = {true, 96}; return;
    case 0x7F59: io_.suspend = {true, 128}; return;
    case 0x7F5A: io_.suspend = {true, 160}; return;
    case 0x7F5B: io_.suspend = {true, 192}; return;
    case 0x7F5C: io_.suspend = {true, 224}; return;
    case 0x7F5D: io_.suspend.enable = false; return;  // resume
    case 0x7F5E: r_.i = false; return;  // the IRQ flag cleared (the line stays: bsnes)
    default: break;
  }
  if (a >= 0x7F60 && a <= 0x7F7F) {
    io_.vector[a & 0x1F] = data;
    return;
  }
  if ((a >= 0x7F80 && a <= 0x7FAF) || (a >= 0x7FC0 && a <= 0x7FEF)) {
    const u32 n = a & 0x3F;
    r_.gpr[n / 3] = set_byte(r_.gpr[n / 3], int(n % 3), data);
  }
}

// --- running ---------------------------------------------------------------------

void Cx4::step(u32 clocks) {
  if (io_.bus.enable) {
    if (io_.bus.pending > clocks) {
      io_.bus.pending = u8(io_.bus.pending - clocks);
    } else {
      io_.bus.enable = false;
      io_.bus.pending = 0;
      if (io_.bus.reading) {
        io_.bus.reading = false;
        r_.mdr = bus_read(io_.bus.address);
      }
      if (io_.bus.writing) {
        io_.bus.writing = false;
        bus_write(io_.bus.address, u8(r_.mdr));
      }
    }
  }
  fraction_ += u64(clocks) * kMaster;
  clock_ += fraction_ / kChip;
  fraction_ %= kChip;
}

void Cx4::run_until(u64 master) {
  while (clock_ < master) {
    if (io_.lock) {
      step(1);
    } else if (io_.suspend.enable) {
      if (!io_.suspend.duration) {
        clock_ = master;  // (until resumed)
        break;
      }
      step(io_.suspend.duration);
      io_.suspend = {false, 0};
    } else if (io_.cache.enable) {
      cache();
    } else if (io_.dma.enable) {
      dma();
    } else if (io_.halt) {
      if (io_.bus.pending) {
        step(1);
        continue;
      }
      clock_ = master;  // (nothing to do)
      break;
    } else {
      execute();
    }
  }
}

void Cx4::halt() {
  io_.halt = true;
  if (!io_.irq) r_.i = irq_line_ = true;  // (IRQ to the SNES)
}

void Cx4::execute() {
  if (!cache()) return halt();
  const u16 op = program_ram_[io_.cache.page][r_.pc];
  advance();
  step(1);
  const u8 hi = u8(op >> 8);
  const u8 reg = op & 0x7F;
  const u8 imm = u8(op);
  const u32 sh = kShifts[hi & 3];
  auto jump = [&](bool take, bool call) {
    if (!take) return;
    if (call) push();
    if (hi & 2) r_.pb = r_.p;  // far
    r_.pc = imm;
    step(2);
  };
  switch (hi >> 2) {
    case 0x00: case 0x01: return;  // NOP / ???
    case 0x02: return jump(true, false);
    case 0x03: return jump(r_.z, false);
    case 0x04: return jump(r_.c, false);
    case 0x05: return jump(r_.n, false);
    case 0x06: return jump(r_.v, false);
    case 0x07:  // WAIT: for the bus port
      if (io_.bus.enable) step(io_.bus.pending);
      return;
    case 0x08: return;  // ???
    case 0x09: {        // SKIP V/C/Z/N: skips the next instruction when the flag is `take`
      const bool flags[4] = {r_.v, r_.c, r_.z, r_.n};
      if (flags[hi & 3] == bool(op & 1)) {
        advance();
        step(1);
      }
      return;
    }
    case 0x0A: return jump(true, true);
    case 0x0B: return jump(r_.z, true);
    case 0x0C: return jump(r_.c, true);
    case 0x0D: return jump(r_.n, true);
    case 0x0E: return jump(r_.v, true);
    case 0x0F:  // RTS
      pull();
      step(2);
      return;
    case 0x10: r_.mar = (r_.mar + 1) & kMask24; return;               // INC MAR
    case 0x11: return;                                                 // ???
    case 0x12: (void)sub(read_register(reg), shifted_a(sh)); return;  // CMPR reg, A<<s
    case 0x13: (void)sub(imm, shifted_a(sh)); return;                 // CMPR imm, A<<s
    case 0x14: (void)sub(shifted_a(sh), read_register(reg)); return;  // CMP A<<s, reg
    case 0x15: (void)sub(shifted_a(sh), imm); return;                 // CMP A<<s, imm
    case 0x16:
      if (hi == 0x59) r_.a = logic(u32(s32(s8(u8(r_.a))))) & kMask24;   // SXB
      if (hi == 0x5A) r_.a = logic(u32(s32(s16(u16(r_.a))))) & kMask24;  // SXW
      return;
    case 0x17: return;
    case 0x18:  // LD A/MDR/MAR, reg; LD P, gpr
      switch (hi & 3) {
        case 0: r_.a = read_register(reg); return;
        case 1: r_.mdr = read_register(reg); return;
        case 2: r_.mar = read_register(reg); return;
        default: r_.p = u16(r_.gpr[op & 15] & 0x7FFF); return;
      }
    case 0x19:  // LD A/MDR/MAR/P, imm
      switch (hi & 3) {
        case 0: r_.a = imm; return;
        case 1: r_.mdr = imm; return;
        case 2: r_.mar = imm; return;
        default: r_.p = imm; return;
      }
    case 0x1A:  // RDRAM byte, A
    case 0x1B: {  // RDRAM byte, DPR + imm
      if ((hi & 3) == 3) return;
      u32 address = ((hi >> 2) == 0x1A ? r_.a : r_.dpr + imm) & 0xFFF;
      if (address >= 0xC00) address -= 0x400;
      r_.ram = set_byte(r_.ram, hi & 3, data_ram_[address]);
      return;
    }
    case 0x1C: r_.rom = data_rom_[r_.a & 0x3FF]; return;  // RDROM A
    case 0x1D: r_.rom = data_rom_[op & 0x3FF]; return;   // RDROM imm
    case 0x1E: return;
    case 0x1F:
      if (hi == 0x7C) r_.p = u16((r_.p & 0x7F00) | imm);              // LD PL, imm
      if (hi == 0x7D) r_.p = u16((imm & 0x7F) << 8 | (r_.p & 0xFF));  // LD PH, imm
      return;
    case 0x20: r_.a = add(shifted_a(sh), read_register(reg)); return;
    case 0x21: r_.a = add(shifted_a(sh), imm); return;
    case 0x22: r_.a = sub(read_register(reg), shifted_a(sh)); return;  // SUBR
    case 0x23: r_.a = sub(imm, shifted_a(sh)); return;
    case 0x24: r_.a = sub(shifted_a(sh), read_register(reg)); return;  // SUB
    case 0x25: r_.a = sub(shifted_a(sh), imm); return;
    case 0x26:  // MUL reg
    case 0x27: {  // MUL imm
      const s64 x = s64(s32(r_.a << 8) >> 8);
      const u32 yv = (hi >> 2) == 0x26 ? read_register(reg) : imm;
      const s64 y = s64(s32(yv << 8) >> 8);
      r_.mul = u64(x * y) & 0xFFFFFFFFFFFFull;
      return;
    }
    case 0x28: r_.a = logic(~(shifted_a(sh) ^ read_register(reg)) & kMask24); return;  // XNOR
    case 0x29: r_.a = logic(~(shifted_a(sh) ^ imm) & kMask24); return;
    case 0x2A: r_.a = logic(shifted_a(sh) ^ read_register(reg)); return;  // XOR
    case 0x2B: r_.a = logic(shifted_a(sh) ^ imm); return;
    case 0x2C: r_.a = logic(shifted_a(sh) & read_register(reg)); return;  // AND
    case 0x2D: r_.a = logic(shifted_a(sh) & imm); return;
    case 0x2E: r_.a = logic(shifted_a(sh) | read_register(reg)); return;  // OR
    case 0x2F: r_.a = logic(shifted_a(sh) | imm); return;
    case 0x30: case 0x31: case 0x32: case 0x33:    // SHR, ASR
    case 0x34: case 0x35: case 0x36: case 0x37: {  // ROR, SHL
      const bool by_imm = (hi >> 2) & 1;
      u32 s = (by_imm ? imm : read_register(reg)) & 0x1F;
      if (s > 24) s = 0;
      const u32 a = r_.a & kMask24;
      u32 v;
      switch ((hi >> 3) & 3) {
        case 0: v = a >> s; break;                                      // SHR
        case 1: v = u32(s32(a << 8) >> 8 >> s) & kMask24; break;        // ASR
        case 2: v = s ? ((a >> s) | (a << (24 - s))) & kMask24 : a; break;  // ROR
        default: v = (a << s) & kMask24; break;                         // SHL
      }
      r_.a = logic(v);
      return;
    }
    case 0x38:  // ST reg, A / MDR
      if (hi == 0xE0) write_register(reg, r_.a);
      if (hi == 0xE1) write_register(reg, r_.mdr);
      return;
    case 0x39: return;
    case 0x3A:    // WRRAM byte, A
    case 0x3B: {  // WRRAM byte, DPR + imm
      if ((hi & 3) == 3) return;
      u32 address = ((hi >> 2) == 0x3A ? r_.a : r_.dpr + imm) & 0xFFF;
      if (address >= 0xC00) address -= 0x400;
      data_ram_[address] = byte_of(r_.ram, hi & 3);
      return;
    }
    case 0x3C: {  // SWAP A, gpr
      const u32 t = r_.a;
      r_.a = r_.gpr[op & 15];
      r_.gpr[op & 15] = t;
      return;
    }
    case 0x3D: return;  // ???
    case 0x3E:          // CLEAR
      r_.a = 0;
      r_.p = 0;
      r_.ram = 0;
      r_.dpr = 0;
      return;
    default:  // $FC-$FF: HALT
      halt();
      return;
  }
}

u32 Cx4::shifted_a(u32 shift) const { return (r_.a << shift) & kMask24; }

u32 Cx4::logic(u32 v) {
  v &= kMask24;
  r_.n = v & 0x800000;
  r_.z = v == 0;
  return v;
}

u32 Cx4::add(u32 x, u32 y) {
  x &= kMask24;
  y &= kMask24;
  const u32 z = x + y;
  r_.n = z & 0x800000;
  r_.z = (z & kMask24) == 0;
  r_.c = z > kMask24;
  r_.v = ~(x ^ y) & (x ^ z) & 0x800000;
  return z & kMask24;
}

u32 Cx4::sub(u32 x, u32 y) {
  x &= kMask24;
  y &= kMask24;
  const s32 z = s32(x) - s32(y);
  r_.n = z & 0x800000;
  r_.z = (u32(z) & kMask24) == 0;
  r_.c = z >= 0;
  r_.v = ~(x ^ y) & (x ^ u32(z)) & 0x800000;  // (as bsnes has it)
  return u32(z) & kMask24;
}

void Cx4::advance() {
  if (++r_.pc == 0) {  // off the end of the page: on into the next
    if (io_.cache.page == 1) return halt();
    io_.cache.page = 1;
    if (io_.cache.lock[io_.cache.page]) return halt();
    r_.pb = r_.p;
    if (!cache()) return halt();
  }
}

bool Cx4::cache() {
  u32 address = (io_.cache.base + u32(r_.pb) * 512) & kMask24;
  if (!io_.cache.preload) {
    if (io_.cache.address[io_.cache.page] == address) return io_.cache.enable = false, true;
    io_.cache.page ^= 1;
    if (io_.cache.address[io_.cache.page] == address) return io_.cache.enable = false, true;
    if (io_.cache.lock[io_.cache.page]) io_.cache.page ^= 1;
    if (io_.cache.lock[io_.cache.page]) return io_.cache.enable = false, false;
  }
  io_.cache.preload = false;
  io_.cache.address[io_.cache.page] = address;
  for (u32 offset = 0; offset < 256; ++offset) {
    step(wait(address));
    u16 word = bus_read(address++);
    step(wait(address));
    word = u16(word | bus_read(address++) << 8);
    program_ram_[io_.cache.page][offset] = word;
  }
  io_.cache.enable = false;
  return true;
}

void Cx4::dma() {
  for (u32 offset = 0; offset < io_.dma.length; ++offset) {
    const u32 source = (io_.dma.source + offset) & kMask24, target = (io_.dma.target + offset) & kMask24;
    if ((is_rom(source) && is_rom(target)) || (is_ram(source) && is_ram(target))) {
      io_.lock = true;
      return;
    }
    step(wait(source));
    const u8 data = bus_read(source);
    step(wait(target));
    bus_write(target, data);
  }
  io_.dma.enable = false;
}

void Cx4::push() {
  for (int n = 7; n > 0; --n) stack_[n] = stack_[n - 1];
  stack_[0] = u32(r_.pb) << 8 | r_.pc;
}

void Cx4::pull() {
  r_.pc = u8(stack_[0]);
  r_.pb = u16((stack_[0] >> 8) & 0x7FFF);
  for (int n = 0; n < 7; ++n) stack_[n] = stack_[n + 1];
  stack_[7] = 0;
}

// --- registers ---------------------------------------------------------------------

u32 Cx4::read_register(u8 address) {
  switch (address) {
    case 0x01: return u32(r_.mul >> 24) & kMask24;
    case 0x02: return u32(r_.mul) & kMask24;
    case 0x03: return r_.mdr;
    case 0x08: return r_.rom;
    case 0x0C: return r_.ram;
    case 0x13: return r_.mar;
    case 0x1C: return r_.dpr;
    case 0x20: return r_.pc;
    case 0x28: return r_.p;
    case 0x2E:  // a read of the cartridge at MAR, into MDR (WAIT for it)
    case 0x2F:
      io_.bus.enable = true;
      io_.bus.reading = true;
      io_.bus.pending = address == 0x2E ? io_.wait_rom : io_.wait_ram;
      io_.bus.address = r_.mar;
      return 0;
    // constants
    case 0x50: return 0x000000;
    case 0x51: return 0xFFFFFF;
    case 0x52: return 0x00FF00;
    case 0x53: return 0xFF0000;
    case 0x54: return 0x00FFFF;
    case 0x55: return 0xFFFF00;
    case 0x56: return 0x800000;
    case 0x57: return 0x7FFFFF;
    case 0x58: return 0x008000;
    case 0x59: return 0x007FFF;
    case 0x5A: return 0xFF7FFF;
    case 0x5B: return 0xFFFF7F;
    case 0x5C: return 0x010000;
    case 0x5D: return 0xFEFFFF;
    case 0x5E: return 0x000100;
    case 0x5F: return 0x00FEFF;
    default:
      if (address >= 0x60) return r_.gpr[address & 15];
      return 0;
  }
}

void Cx4::write_register(u8 address, u32 data) {
  data &= kMask24;
  switch (address) {
    case 0x01: r_.mul = (r_.mul & 0xFFFFFFull) | u64(data) << 24; return;
    case 0x02: r_.mul = (r_.mul & ~0xFFFFFFull) | data; return;
    case 0x03: r_.mdr = data; return;
    case 0x08: r_.rom = data; return;
    case 0x0C: r_.ram = data; return;
    case 0x13: r_.mar = data; return;
    case 0x1C: r_.dpr = data; return;
    case 0x20: r_.pc = u8(data); return;
    case 0x28: r_.p = u16(data & 0x7FFF); return;
    case 0x2E:  // a write of MDR to the cartridge at MAR
    case 0x2F:
      io_.bus.enable = true;
      io_.bus.writing = true;
      io_.bus.pending = address == 0x2E ? io_.wait_rom : io_.wait_ram;
      io_.bus.address = r_.mar;
      return;
    default:
      if (address >= 0x60) r_.gpr[address & 15] = data;
      return;
  }
}

void Cx4::serialize(Archive& ar) {
  ar.io(data_ram_);
  ar.io(program_ram_);
  ar.io(r_);
  ar.io(io_);
  ar.io(stack_);
  ar.io(irq_line_);
  ar.io(clock_);
  ar.io(fraction_);
}

}  // namespace emu::snes
