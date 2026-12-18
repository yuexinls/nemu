// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/gsu.h"

namespace emu::snes {

void Gsu::power() {
  r_.fill(0);
  sfr_ = 0;
  pbr_ = rombr_ = rambr_ = cfgr_ = scbr_ = clsr_ = scmr_ = bramr_ = 0;
  cbr_ = 0;
  colr_ = por_ = 0;
  sreg_ = dreg_ = 0;
  pipeline_ = 0x01;
  r15_written_ = true;
  ram_addr_ = 0;
  rom_buffer_ = 0;
  rom_ready_at_ = 0;
  cache_.fill(0);
  flush_cache();
  pixel_group_ = -1;
}

void Gsu::flush_cache() { cache_valid_.fill(false); }

// ---- the SNES's side ----------------------------------------------------------

u8 Gsu::read_io(u16 addr, u8 open_bus) {
  if (addr >= 0x3100 && addr < 0x3300) return cache_[addr - 0x3100];
  if (addr >= 0x3000 && addr < 0x3020) {
    const u16 v = r_[(addr >> 1) & 15];
    return (addr & 1) ? u8(v >> 8) : u8(v);
  }
  switch (addr) {
    case 0x3030: return u8((sfr_ & ~kR) | (clock_ < rom_ready_at_ ? kR : 0));
    case 0x3031: {  // (reading the high byte acknowledges the interrupt)
      const u8 v = u8(sfr_ >> 8);
      sfr_ &= u16(~kIrq);
      return v;
    }
    case 0x3033: return bramr_;
    case 0x3034: return pbr_;
    case 0x3036: return rombr_;
    case 0x303B: return 0x04;  // VCR: GSU-2
    case 0x303C: return rambr_;
    case 0x303E: return u8(cbr_);
    case 0x303F: return u8(cbr_ >> 8);
    default: return open_bus;
  }
}

void Gsu::write_io(u16 addr, u8 data) {
  if (addr >= 0x3100 && addr < 0x3300) {
    const u16 i = u16(addr - 0x3100);
    cache_[i] = data;
    if ((i & 15) == 15) cache_valid_[i >> 4] = true;  // (a line counts once its last byte is in)
    return;
  }
  if (addr >= 0x3000 && addr < 0x3020) {
    const int n = (addr >> 1) & 15;
    r_[size_t(n)] = (addr & 1) ? u16(data << 8 | (r_[size_t(n)] & 0xFF)) : u16((r_[size_t(n)] & 0xFF00) | data);
    if (n == 14) update_rom_buffer();
    if (n == 15) r15_written_ = true;
    if (addr == 0x301F) sfr_ |= kG;  // writing R15's high byte starts the GSU
    return;
  }
  switch (addr) {
    case 0x3030:
      sfr_ = u16((sfr_ & 0xFF00) | data);
      if (!(data & kG)) {  // stopped from outside
        cbr_ = 0;
        flush_cache();
      }
      break;
    case 0x3031: sfr_ = u16(data << 8 | (sfr_ & 0xFF)); break;
    case 0x3033: bramr_ = data & 1; break;
    case 0x3034:
      pbr_ = data & 0x7F;
      flush_cache();
      break;
    case 0x3037: cfgr_ = data; break;
    case 0x3038: scbr_ = data; break;
    case 0x3039: clsr_ = data & 1; break;
    case 0x303A: scmr_ = data; break;
    default: break;
  }
}

// ---- memory -------------------------------------------------------------------

// Banks $00-$3F: 32 KiB of ROM each (both halves of the bank show it); $40-$5F:
// 64 KiB each; $70-$71: the game pak RAM.
u8 Gsu::rom_read(u8 bank, u16 addr) const {
  if (rom_.empty()) return 0;
  bank &= 0x7F;
  const u32 off = bank < 0x40 ? u32(bank) * 0x8000 + (addr & 0x7FFF) : u32(bank - 0x40) * 0x10000 + addr;
  return rom_[off % rom_.size()];
}

u8 Gsu::read_bus(u8 bank, u16 addr) {
  bank &= 0x7F;
  if (bank <= 0x5F) return rom_read(bank, addr);
  if (bank >= 0x70 && bank <= 0x71) return ram_at(u32(bank & 1) << 16 | addr);
  return 0;
}

u8 Gsu::fetch_code(u16 addr) {
  const u16 off = u16(addr - cbr_);
  if (off < 512) {
    const int line = off >> 4;
    if (!cache_valid_[size_t(line)]) {
      const u16 base = u16(off & 0x1F0);
      for (int i = 0; i < 16; ++i) {
        tick(mem_clocks());
        cache_[size_t(base + i)] = read_bus(pbr_, u16(cbr_ + base + i));
      }
      cache_valid_[size_t(line)] = true;
    } else {
      tick(fast_clocks());
    }
    return cache_[off];
  }
  tick(mem_clocks());
  return read_bus(pbr_, addr);
}

u8 Gsu::ram_read(u16 addr) {
  tick(mem_clocks());
  ram_addr_ = addr;
  return ram_at(u32(rambr_ & 1) << 16 | addr);
}

void Gsu::ram_write(u16 addr, u8 v) {
  tick(mem_clocks());
  ram_addr_ = addr;
  ram_at(u32(rambr_ & 1) << 16 | addr) = v;
}

// Words: the low byte at the address, the high byte at the address with bit 0 flipped.
u16 Gsu::ram_read_word(u16 addr) {
  const u8 lo = ram_read(addr);
  const u8 hi = ram_read(u16(addr ^ 1));
  ram_addr_ = addr;
  return u16(hi << 8 | lo);
}

void Gsu::ram_write_word(u16 addr, u16 v) {
  ram_write(addr, u8(v));
  ram_write(u16(addr ^ 1), u8(v >> 8));
  ram_addr_ = addr;
}

void Gsu::update_rom_buffer() {
  rom_buffer_ = rom_read(rombr_, r_[14]);
  rom_ready_at_ = clock_ + u64(mem_clocks());
}

void Gsu::wait_rom_buffer() {
  if (clock_ < rom_ready_at_) clock_ = rom_ready_at_;
}

// ---- execution ----------------------------------------------------------------

void Gsu::run_until(u64 master) {
  while (clock_ < master) {
    if (!go()) {
      clock_ = master;
      return;
    }
    // Without its bus (RON / RAN cleared by the SNES), the GSU waits for it.
    const u16 next = r15_written_ ? r_[15] : u16(r_[15] + 1);
    const u16 off = u16(next - cbr_);
    const bool cached = off < 512 && cache_valid_[off >> 4];
    if (!cached && ((pbr_ <= 0x5F && !(scmr_ & 0x10)) || (pbr_ >= 0x70 && !(scmr_ & 0x08)))) {
      tick(fast_clocks());
      continue;
    }
    step();
  }
}

void Gsu::step() { execute(pipe()); }

u8 Gsu::pipe() {
  const u8 op = pipeline_;
  if (!r15_written_) ++r_[15];
  r15_written_ = false;
  pipeline_ = fetch_code(r_[15]);
  return op;
}

void Gsu::set_reg(int n, u16 v) {
  r_[size_t(n)] = v;
  if (n == 14) update_rom_buffer();
  if (n == 15) r15_written_ = true;
}

void Gsu::done() {
  sfr_ &= u16(~(kAlt1 | kAlt2 | kB));
  sreg_ = dreg_ = 0;
}

void Gsu::flags_sz(u16 v) {
  sfr_ = u16((sfr_ & ~(kS | kZ)) | ((v & 0x8000) ? kS : 0) | (v == 0 ? kZ : 0));
}

u8 Gsu::color(u8 source) const {
  if (por_ & 0x04) return u8((colr_ & 0xF0) | (source >> 4));    // the source's high nibble
  if (por_ & 0x08) return u8((colr_ & 0xF0) | (source & 0x0F));  // the high nibble frozen
  return source;
}

// Where pixel (x, y) is in the game pak RAM: the screen is a column-major
// grid of SNES tiles (128, 160 or 192 lines high; or the OBJ layout, 16x16
// tiles in four 128x128 quarters) from SCBR x 1 KiB.
u32 Gsu::pixel_address(u8 x, u8 y, int& bpp) const {
  const int md = scmr_ & 3;
  bpp = md == 0 ? 2 : md == 3 ? 8 : 4;
  int ht = ((scmr_ >> 2) & 1) | ((scmr_ >> 4) & 2);
  if (por_ & 0x10) ht = 3;
  u32 cn;
  switch (ht) {
    case 0: cn = u32((x & 0xF8) << 1) + u32((y & 0xF8) >> 3); break;
    case 1: cn = u32((x & 0xF8) << 1) + u32((x & 0xF8) >> 1) + u32((y & 0xF8) >> 3); break;
    case 2: cn = u32((x & 0xF8) << 1) + u32(x & 0xF8) + u32((y & 0xF8) >> 3); break;
    default: cn = u32((y & 0x80) << 2) + u32((x & 0x80) << 1) + u32((y & 0x78) << 1) + u32((x & 0x78) >> 3); break;
  }
  return u32(scbr_) * 1024 + cn * u32(bpp * 8) + u32((y & 7) << 1);
}

void Gsu::plot() {
  const u8 x = u8(r_[1]), y = u8(r_[2]);
  r_[1] = u16(r_[1] + 1);
  tick(fast_clocks());
  if (!(por_ & 0x01)) {  // colour 0 is transparent unless POR bit 0
    if ((scmr_ & 3) == 3) {
      if ((por_ & 0x08) ? (colr_ & 0x0F) == 0 : colr_ == 0) return;
    } else if ((colr_ & 0x0F) == 0) {
      return;
    }
  }
  u8 c = colr_;
  if ((por_ & 0x02) && (scmr_ & 3) != 3) {  // dither: odd pixels take the high nibble
    if ((x ^ y) & 1) c >>= 4;
    c &= 0x0F;
  }
  int bpp;
  const u32 base = pixel_address(x, y, bpp);
  const int group = (y << 5) | (x >> 3);
  if (group != pixel_group_) {  // the pixel cache writes its 8 pixels back
    if (pixel_group_ >= 0) tick(mem_clocks() * bpp);
    pixel_group_ = group;
  }
  const u8 bit = u8(0x80 >> (x & 7));
  for (int p = 0; p < bpp; ++p) {
    u8& b = ram_at(base + u32((p >> 1) * 16 + (p & 1)));
    b = ((c >> p) & 1) ? u8(b | bit) : u8(b & ~bit);
  }
}

u16 Gsu::rpix() {
  const u8 x = u8(r_[1]), y = u8(r_[2]);
  int bpp;
  const u32 base = pixel_address(x, y, bpp);
  if (pixel_group_ >= 0) tick(mem_clocks() * bpp);  // (the pixel cache is written back first)
  pixel_group_ = -1;
  const u8 bit = u8(0x80 >> (x & 7));
  u16 v = 0;
  for (int p = 0; p < bpp; ++p) {
    tick(mem_clocks());
    if (ram_at(base + u32((p >> 1) * 16 + (p & 1))) & bit) v = u16(v | (1 << p));
  }
  return v;
}

void Gsu::execute(u8 op) {
  const int alt = (sfr_ >> 8) & 3;
  const int n = op & 15;
  auto rn = [&]() -> u16 { return r_[size_t(n)]; };
  auto set_flag = [&](u16 f, bool on) { sfr_ = on ? u16(sfr_ | f) : u16(sfr_ & ~f); };
  auto branch = [&](bool take) {
    const s8 d = s8(pipe());
    if (take) set_reg(15, u16(r_[15] + d));
  };
  auto add = [&](u16 a, u16 b, int carry) {
    const int r = a + b + carry;
    set_flag(kOv, (~(a ^ b) & (a ^ r) & 0x8000) != 0);
    set_flag(kCy, r >= 0x10000);
    flags_sz(u16(r));
    return u16(r);
  };
  auto sub = [&](u16 a, u16 b, int borrow) {
    const int r = a - b - borrow;
    set_flag(kOv, ((a ^ b) & (a ^ r) & 0x8000) != 0);
    set_flag(kCy, r >= 0);
    flags_sz(u16(r));
    return u16(r);
  };
  const bool cy = sfr_ & kCy;

  switch (op) {
    case 0x00:  // STOP
      sfr_ &= u16(~kG);
      sfr_ |= kIrq;  // (the line to the SNES only if CFGR does not mask it)
      pipeline_ = 0x01;
      r15_written_ = true;
      done();
      return;
    case 0x01:  // NOP
      done();
      return;
    case 0x02:  // CACHE
      if (cbr_ != (r_[15] & 0xFFF0)) {
        cbr_ = u16(r_[15] & 0xFFF0);
        flush_cache();
      }
      done();
      return;
    case 0x03: {  // LSR
      const u16 v = sreg();
      set_flag(kCy, v & 1);
      const u16 r = u16(v >> 1);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x04: {  // ROL
      const u16 v = sreg();
      const u16 r = u16((v << 1) | (cy ? 1 : 0));
      set_flag(kCy, v & 0x8000);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    // Branches (one signed byte; the next byte, the delay slot, runs first).
    case 0x05: branch(true); return;
    case 0x06: branch(bool(sfr_ & kS) == bool(sfr_ & kOv)); return;  // BGE
    case 0x07: branch(bool(sfr_ & kS) != bool(sfr_ & kOv)); return;  // BLT
    case 0x08: branch(!(sfr_ & kZ)); return;
    case 0x09: branch(sfr_ & kZ); return;
    case 0x0A: branch(!(sfr_ & kS)); return;
    case 0x0B: branch(sfr_ & kS); return;
    case 0x0C: branch(!cy); return;
    case 0x0D: branch(cy); return;
    case 0x0E: branch(!(sfr_ & kOv)); return;
    case 0x0F: branch(sfr_ & kOv); return;
    case 0x3C: {  // LOOP
      const u16 r = u16(r_[12] - 1);
      r_[12] = r;
      flags_sz(r);
      if (r != 0) set_reg(15, r_[13]);
      done();
      return;
    }
    case 0x3D: sfr_ = u16((sfr_ & ~kB) | kAlt1); return;  // ALT1
    case 0x3E: sfr_ = u16((sfr_ & ~kB) | kAlt2); return;  // ALT2
    case 0x3F: sfr_ = u16((sfr_ & ~kB) | kAlt1 | kAlt2); return;  // ALT3
    case 0x4C:  // PLOT / RPIX
      if (alt & 1) {
        const u16 v = rpix();
        flags_sz(v);
        set_dreg(v);
      } else {
        plot();
      }
      done();
      return;
    case 0x4D: {  // SWAP
      const u16 r = u16(sreg() >> 8 | sreg() << 8);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x4E:  // COLOR / CMODE
      if (alt & 1) por_ = u8(sreg() & 0x1F);
      else colr_ = color(u8(sreg()));
      done();
      return;
    case 0x4F: {  // NOT
      const u16 r = u16(~sreg());
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x70: {  // MERGE: R7's high byte, R8's high byte
      const u16 r = u16((r_[7] & 0xFF00) | (r_[8] >> 8));
      set_flag(kS, (r & 0x8080) != 0);
      set_flag(kZ, (r & 0xF0F0) != 0);  // (set when the high nibbles are not all clear: PeterLemon's hardware results)
      set_flag(kOv, (r & 0xC0C0) != 0);
      set_flag(kCy, (r & 0xE0E0) != 0);
      set_dreg(r);
      done();
      return;
    }
    case 0x90:  // SBK: the source to the last RAM address used
      ram_write_word(ram_addr_, sreg());
      done();
      return;
    case 0x95: {  // SEX
      const u16 r = u16(s16(s8(sreg())));
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x96: {  // ASR / DIV2
      const u16 v = sreg();
      set_flag(kCy, v & 1);
      const u16 r = (alt & 1) && v == 0xFFFF ? 0 : u16(s16(v) >> 1);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x97: {  // ROR
      const u16 v = sreg();
      const u16 r = u16((v >> 1) | (cy ? 0x8000 : 0));
      set_flag(kCy, v & 1);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x9E: {  // LOB
      const u16 r = u16(sreg() & 0xFF);
      set_flag(kS, r & 0x80);
      set_flag(kZ, r == 0);
      set_dreg(r);
      done();
      return;
    }
    case 0x9F: {  // FMULT / LMULT: source x R6, signed, 32 bits
      const s32 p = s32(s16(sreg())) * s32(s16(r_[6]));
      if (alt & 1) r_[4] = u16(p);
      const u16 r = u16(u32(p) >> 16);
      set_flag(kCy, (u32(p) >> 15) & 1);
      flags_sz(r);
      set_dreg(r);
      tick(((cfgr_ & 0x20) ? 3 : 7) * fast_clocks());
      done();
      return;
    }
    case 0xC0: {  // HIB
      const u16 r = u16(sreg() >> 8);
      set_flag(kS, r & 0x80);
      set_flag(kZ, r == 0);
      set_dreg(r);
      done();
      return;
    }
    case 0xDF:  // GETC / RAMB / ROMB
      if (alt == 2) {
        rambr_ = u8(sreg() & 1);
      } else if (alt == 3) {
        wait_rom_buffer();
        rombr_ = u8(sreg() & 0x7F);
      } else {
        wait_rom_buffer();
        colr_ = color(rom_buffer_);
      }
      done();
      return;
    case 0xEF: {  // GETB / GETBH / GETBL / GETBS
      wait_rom_buffer();
      const u8 b = rom_buffer_;
      u16 r;
      switch (alt) {
        case 0: r = b; break;
        case 1: r = u16(b << 8 | (sreg() & 0xFF)); break;
        case 2: r = u16((sreg() & 0xFF00) | b); break;
        default: r = u16(s16(s8(b))); break;
      }
      set_dreg(r);
      done();
      return;
    }
    default: break;
  }

  switch (op >> 4) {
    case 0x1:  // TO Rn (MOVE Rn after WITH)
      if (sfr_ & kB) {
        set_reg(n, sreg());
        done();
      } else {
        dreg_ = u8(n);
      }
      return;
    case 0x2:  // WITH Rn
      sreg_ = dreg_ = u8(n);
      sfr_ |= kB;
      return;
    case 0x3:  // STW (Rn) / STB (Rn)
      if (alt & 1) ram_write(rn(), u8(sreg()));
      else ram_write_word(rn(), sreg());
      done();
      return;
    case 0x4:  // LDW (Rn) / LDB (Rn)
      set_dreg((alt & 1) ? ram_read(rn()) : ram_read_word(rn()));
      done();
      return;
    case 0x5: {  // ADD Rn / ADC Rn / ADD #n / ADC #n
      const u16 b = (alt & 2) ? u16(n) : rn();
      set_dreg(add(sreg(), b, (alt & 1) && cy ? 1 : 0));
      done();
      return;
    }
    case 0x6: {  // SUB Rn / SBC Rn / SUB #n / CMP Rn
      if (alt == 3) {
        sub(sreg(), rn(), 0);
      } else {
        const u16 b = alt == 2 ? u16(n) : rn();
        set_dreg(sub(sreg(), b, alt == 1 && !cy ? 1 : 0));
      }
      done();
      return;
    }
    case 0x7: {  // AND Rn / BIC Rn / AND #n / BIC #n
      const u16 b = (alt & 2) ? u16(n) : rn();
      const u16 r = (alt & 1) ? u16(sreg() & ~b) : u16(sreg() & b);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0x8: {  // MULT Rn / UMULT Rn / MULT #n / UMULT #n (8 x 8 bits)
      const u16 b = (alt & 2) ? u16(n) : rn();
      const u16 r = (alt & 1) ? u16(u16(sreg() & 0xFF) * u16(b & 0xFF)) : u16(s16(s8(sreg())) * s16(s8(b)));
      flags_sz(r);
      set_dreg(r);
      if (!(cfgr_ & 0x20)) tick(fast_clocks());
      done();
      return;
    }
    case 0x9:
      if (n >= 1 && n <= 4) {  // LINK #n
        r_[11] = u16(r_[15] + n);
      } else if (n >= 8 && n <= 13) {  // JMP Rn / LJMP Rn
        if (alt & 1) {
          pbr_ = u8(rn() & 0x7F);
          set_reg(15, sreg());
          cbr_ = u16(r_[15] & 0xFFF0);
          flush_cache();
        } else {
          set_reg(15, rn());
        }
      }
      done();
      return;
    case 0xA: {  // IBT Rn,#pp / LMS Rn,(yy) / SMS (yy),Rn
      const u8 imm = pipe();
      if (alt == 1) set_reg(n, ram_read_word(u16(imm << 1)));
      else if (alt == 2) ram_write_word(u16(imm << 1), rn());
      else set_reg(n, u16(s16(s8(imm))));
      done();
      return;
    }
    case 0xB:  // FROM Rn (MOVES Rn after WITH)
      if (sfr_ & kB) {
        const u16 v = rn();
        set_flag(kOv, v & 0x80);
        flags_sz(v);
        set_dreg(v);
        done();
      } else {
        sreg_ = u8(n);
      }
      return;
    case 0xC: {  // OR Rn / XOR Rn / OR #n / XOR #n
      const u16 b = (alt & 2) ? u16(n) : rn();
      const u16 r = (alt & 1) ? u16(sreg() ^ b) : u16(sreg() | b);
      flags_sz(r);
      set_dreg(r);
      done();
      return;
    }
    case 0xD: {  // INC Rn
      const u16 r = u16(rn() + 1);
      flags_sz(r);
      set_reg(n, r);
      done();
      return;
    }
    case 0xE: {  // DEC Rn
      const u16 r = u16(rn() - 1);
      flags_sz(r);
      set_reg(n, r);
      done();
      return;
    }
    case 0xF: {  // IWT Rn,#xxxx / LM Rn,(xxxx) / SM (xxxx),Rn
      const u8 lo = pipe();
      const u8 hi = pipe();
      const u16 imm = u16(hi << 8 | lo);
      if (alt == 1) set_reg(n, ram_read_word(imm));
      else if (alt == 2) ram_write_word(imm, rn());
      else set_reg(n, imm);
      done();
      return;
    }
    default: done(); return;
  }
}

void Gsu::serialize(Archive& ar) {
  ar.io(r_);
  ar.io(sfr_);
  ar.io(pbr_);
  ar.io(rombr_);
  ar.io(rambr_);
  ar.io(cfgr_);
  ar.io(scbr_);
  ar.io(clsr_);
  ar.io(scmr_);
  ar.io(bramr_);
  ar.io(cbr_);
  ar.io(colr_);
  ar.io(por_);
  ar.io(sreg_);
  ar.io(dreg_);
  ar.io(pipeline_);
  ar.io(r15_written_);
  ar.io(ram_addr_);
  ar.io(rom_buffer_);
  ar.io(rom_ready_at_);
  ar.io(cache_);
  ar.io(cache_valid_);
  ar.io(clock_);
  ar.io(pixel_group_);
}

}  // namespace emu::snes
