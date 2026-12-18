// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Mapper behaviour that blargg's and Holy Mapperel's ROMs cannot see, and
// save-state completeness for every mapper. Every test ROM is built so that
// each 8 KB PRG block holds its own block number and each 1 KB CHR block holds
// its own block number: reading an address then tells exactly what is mapped.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "nes/core/mapper.h"

using namespace emu;
using namespace emu::nes;

namespace {

struct Spec {
  int mapper = 0;
  int prg16 = 8;            // PRG size in 16 KB units
  int chr8 = 8;             // CHR ROM size in 8 KB units (0 = CHR RAM)
  bool vertical = false;
  bool four_screen = false;
  bool battery = false;
  int submapper = 0;        // >0 makes the header NES 2.0
  int prg_ram_k = 8;        // 0 = none (NES 2.0 only; iNES 1 always gets 8 KB)
  int chr_ram_k = 8;
  bool nes2() const { return submapper > 0 || prg_ram_k != 8 || chr_ram_k != 8; }
};

std::vector<u8> make_rom(const Spec& s) {
  std::vector<u8> rom(16, 0);
  rom[0] = 'N'; rom[1] = 'E'; rom[2] = 'S'; rom[3] = 0x1A;
  rom[4] = static_cast<u8>(s.prg16);
  rom[5] = static_cast<u8>(s.chr8);
  rom[6] = static_cast<u8>(((s.mapper & 0x0F) << 4) | (s.vertical ? 1 : 0) | (s.battery ? 2 : 0) | (s.four_screen ? 8 : 0));
  rom[7] = static_cast<u8>(s.mapper & 0xF0);
  if (s.nes2()) {
    rom[7] |= 0x08;
    rom[8] = static_cast<u8>(s.submapper << 4);
    auto shift = [](int k) -> u8 {  // size in KB -> NES 2.0 shift count (64 << n bytes)
      if (k == 0) return 0;
      u8 n = 1;
      while ((64 << n) < k * 1024) ++n;
      return n;
    };
    rom[10] = static_cast<u8>(s.battery ? (shift(s.prg_ram_k) << 4) : shift(s.prg_ram_k));
    rom[11] = shift(s.chr_ram_k);
  }
  for (int b = 0; b < s.prg16 * 2; ++b) rom.insert(rom.end(), 0x2000, static_cast<u8>(b));
  for (int b = 0; b < s.chr8 * 8; ++b) rom.insert(rom.end(), 0x400, static_cast<u8>(b));
  return rom;
}

struct Board {
  std::unique_ptr<Cartridge> cart;
  Mapper* m = nullptr;
  u64 clock = 100;

  explicit Board(const Spec& s, MapperOptions opt = {}) {
    const auto rom = make_rom(s);
    std::string err;
    cart = Cartridge::load(rom.data(), rom.size(), opt, err);
    if (!cart) {
      std::fprintf(stderr, "board load failed: %s\n", err.c_str());
      return;
    }
    m = &cart->mapper();
    m->attach_clock(&clock);
  }
  int prg(u16 addr) const {  // which block is mapped at addr; -1 if the cartridge leaves the bus alone
    u8 v;
    return m->cpu_peek(addr, v) ? v : -1;
  }
  int chr(u16 addr) { return m->ppu_read(addr); }
  unsigned nametable_page(unsigned table) const { return m->nametable_page(table); }
  void w(u16 addr, u8 v) { m->cpu_write(addr, v); }
  // MMC1: a 5-bit value, LSB first, one write every 4 cycles.
  void mmc1(u16 addr, u8 value5) {
    for (int i = 0; i < 5; ++i) {
      clock += 4;
      w(addr, (value5 >> i) & 1);
    }
  }
  // MMC3 A12 edge: stay low for `low` dots, then rise.
  void a12_pulse(u64 low, u64& t) {
    m->ppu_address(0x0000, t);
    t += low;
    m->ppu_address(0x1000, t);
    t += 4;
  }
};

}  // namespace

int main(int, char**) {
  // ===== UxROM (2) and mapper 180 =====
  {
    Board b({.mapper = 2, .prg16 = 8, .chr8 = 0});
    b.w(0x8000, 3);
    CHECK_EQ(b.prg(0x8000), 6);   // 16 KB bank 3 = blocks 6,7
    CHECK_EQ(b.prg(0xBFFF), 7);
    CHECK_EQ(b.prg(0xC000), 14);  // last 16 KB bank fixed
    b.w(0xFFFF, 9);               // any write in $8000-$FFFF; bank numbers wrap
    CHECK_EQ(b.prg(0x8000), 2);
    b.m->ppu_write(0x0123, 0x5A);  // CHR RAM
    CHECK_EQ(b.chr(0x0123), 0x5A);
  }
  {
    Board b({.mapper = 180, .prg16 = 8, .chr8 = 0});
    b.w(0x8000, 3);
    CHECK_EQ(b.prg(0x8000), 0);   // first bank fixed
    CHECK_EQ(b.prg(0xC000), 6);   // switchable half is $C000
  }
  {
    Board plain({.mapper = 2, .prg16 = 8, .chr8 = 0});
    Board conflict({.mapper = 2, .prg16 = 8, .chr8 = 0, .submapper = 2});
    plain.w(0x8000 + 0x4000 * 0 + 0x4000, 3);   // $C000 holds block 14 (value $0E): $03 & $0E = $02
    conflict.w(0xC000, 3);
    CHECK_EQ(plain.prg(0x8000), 6);      // no bus conflict: the value written is used
    CHECK_EQ(conflict.prg(0x8000), 4);   // bus conflict: ANDed with the ROM byte there
  }

  // ===== CNROM (3), AxROM (7), Color Dreams (11), GxROM (66) =====
  {
    Board b({.mapper = 3, .prg16 = 2, .chr8 = 4});
    CHECK_EQ(b.prg(0x8000), 0);
    CHECK_EQ(b.prg(0xC000), 2);    // a 32 KB image is not banked: blocks 0..3 run straight through
    CHECK_EQ(b.prg(0xE000), 3);
    b.w(0x8000, 2);
    CHECK_EQ(b.chr(0x0000), 16);   // 8 KB bank 2 = 1 KB blocks 16..23
    CHECK_EQ(b.chr(0x1C00), 23);
    b.w(0x8000, 6);               // wraps modulo the 4 banks present
    CHECK_EQ(b.chr(0x0000), 16);
  }
  {
    Board b({.mapper = 7, .prg16 = 8, .chr8 = 0});
    b.w(0x8000, 0x02);
    CHECK_EQ(b.prg(0x8000), 8);    // 32 KB bank 2 = blocks 8..11
    CHECK_EQ(b.prg(0xE000), 11);
    CHECK_EQ(b.nametable_page(0), 0);
    CHECK_EQ(b.nametable_page(3), 0);
    b.w(0x8000, 0x12);             // bit 4: second single-screen page
    CHECK_EQ(b.nametable_page(0), 1);
    CHECK_EQ(b.nametable_page(2), 1);
    CHECK_EQ(b.prg(0x8000), 8);
  }
  {
    Board b({.mapper = 7, .prg16 = 16, .chr8 = 0});  // 256 KB: all three bank bits matter
    b.w(0x8000, 0x05);
    CHECK_EQ(b.prg(0x8000), 20);
  }
  {
    Board b({.mapper = 11, .prg16 = 8, .chr8 = 4});
    b.w(0x8000, 0x21);  // PRG 32 KB bank 1 (bits 0-1), CHR 8 KB bank 2 (bits 4-7)
    CHECK_EQ(b.prg(0x8000), 4);
    CHECK_EQ(b.chr(0x0000), 16);
    b.w(0x8000, 0x03);  // both PRG bits
    CHECK_EQ(b.prg(0x8000), 12);
  }
  {
    Board b({.mapper = 66, .prg16 = 8, .chr8 = 4});
    b.w(0x8000, 0x12);  // PRG bank (bits 4-5) = 1, CHR bank (bits 0-1) = 2
    CHECK_EQ(b.prg(0x8000), 4);
    CHECK_EQ(b.chr(0x0000), 16);
    b.w(0x8000, 0x30);  // both PRG bits
    CHECK_EQ(b.prg(0x8000), 12);
  }

  // ===== BNROM / NINA-001 (34), Irem 74161 (78) =====
  {
    Board b({.mapper = 34, .prg16 = 8, .chr8 = 0});  // CHR RAM -> BNROM
    b.w(0x8000, 2);
    CHECK_EQ(b.prg(0x8000), 8);
    CHECK_EQ(b.prg(0xE000), 11);
  }
  // Boards without RAM logic: $6000-$7FFF is RAM if the header gives the cartridge
  // some (iNES 1.0 always: 8 KB), open bus if a NES 2.0 header says there is none.
  for (int mapper : {2, 3, 7, 11, 28, 34, 66, 78, 180}) {
    Board with({.mapper = mapper, .prg16 = 8, .chr8 = mapper == 3 || mapper == 11 || mapper == 66 || mapper == 78 ? 4 : 0});
    with.w(0x6123, 0x5C);
    with.w(0x7FFF, 0x77);
    CHECK_EQ(with.prg(0x6123), 0x5C);
    CHECK_EQ(with.prg(0x7FFF), 0x77);
    Board without({.mapper = mapper, .prg16 = 8, .chr8 = 0, .submapper = 0, .prg_ram_k = 0, .chr_ram_k = 8});
    without.w(0x6123, 0x5C);
    CHECK_EQ(without.prg(0x6123), -1);
    if (with.prg(0x6123) != 0x5C || without.prg(0x6123) != -1) std::fprintf(stderr, "  (mapper %d)\n", mapper);
  }
  {
    Board b({.mapper = 34, .prg16 = 8, .chr8 = 8});  // CHR ROM -> NINA-001
    b.w(0x7FFD, 1);
    b.w(0x7FFE, 5);
    b.w(0x7FFF, 9);
    CHECK_EQ(b.prg(0x8000), 4);
    CHECK_EQ(b.chr(0x0000), 20);   // 4 KB bank 5
    CHECK_EQ(b.chr(0x1000), 36);   // 4 KB bank 9
    b.w(0x6000, 0x77);             // the rest of $6000-$7FFC is RAM
    CHECK_EQ(b.prg(0x6000), 0x77);
  }
  {
    Board b({.mapper = 78, .prg16 = 8, .chr8 = 8, .submapper = 3});
    b.w(0x8000, 0x35);  // CHR 3, mirroring bit 0, PRG 5
    CHECK_EQ(b.prg(0x8000), 10);
    CHECK_EQ(b.prg(0xC000), 14);
    CHECK_EQ(b.chr(0x0000), 24);
    CHECK_EQ(b.nametable_page(1), 0);  // Holy Diver: bit 3 clear -> horizontal ($2000 and $2400 share a page)
    CHECK_EQ(b.nametable_page(2), 1);
    b.w(0x8000, 0x3D);                 // bit 3 set -> vertical
    CHECK_EQ(b.nametable_page(1), 1);
    CHECK_EQ(b.nametable_page(2), 0);
  }

  // ===== MMC1 (1) =====
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16});
    CHECK_EQ(b.prg(0x8000), 0);    // power-on: PRG mode 3, bank 0 at $8000, last at $C000
    CHECK_EQ(b.prg(0xC000), 30);
    CHECK_EQ(b.prg(0xE000), 31);
    b.mmc1(0xE000, 3);
    CHECK_EQ(b.prg(0x8000), 6);
    CHECK_EQ(b.prg(0xA000), 7);
    CHECK_EQ(b.prg(0xC000), 30);
    b.mmc1(0x8000, 0x0A);          // PRG mode 2: first bank fixed, $C000 switches; vertical mirroring
    CHECK_EQ(b.prg(0x8000), 0);
    CHECK_EQ(b.prg(0xC000), 6);
    CHECK_EQ(b.nametable_page(1), 1);
    CHECK_EQ(b.nametable_page(2), 0);
    b.mmc1(0x8000, 0x02);          // PRG mode 0: one 32 KB bank (low bit of the bank number ignored)
    b.mmc1(0xE000, 5);
    CHECK_EQ(b.prg(0x8000), 8);
    CHECK_EQ(b.prg(0xC000), 10);
    CHECK_EQ(b.nametable_page(1), 1);
    for (int mirror = 0; mirror < 4; ++mirror) {
      b.mmc1(0x8000, static_cast<u8>(0x0C | mirror));
      const unsigned t = 1;
      const unsigned expect = mirror == 0 ? 0 : mirror == 1 ? 1 : mirror == 2 ? (t & 1) : (t >> 1);
      CHECK_EQ(b.nametable_page(t), expect);
    }
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16});
    b.mmc1(0x8000, 0x0C);          // CHR 8 KB mode
    b.mmc1(0xA000, 6);
    CHECK_EQ(b.chr(0x0000), 24);   // (6 & 0x1E) >> 1 = 3 -> blocks 24..31
    CHECK_EQ(b.chr(0x1C00), 31);
    b.mmc1(0x8000, 0x1C);          // CHR 4 KB mode
    b.mmc1(0xA000, 5);
    b.mmc1(0xC000, 9);
    CHECK_EQ(b.chr(0x0000), 20);
    CHECK_EQ(b.chr(0x1000), 36);
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16});
    // A write with bit 7 set aborts a partial sequence and forces PRG mode 3.
    b.mmc1(0x8000, 0x00);          // control = 0: PRG mode 0, single-screen
    b.clock += 4; b.w(0xE000, 1);  // two stray bits of a new sequence ...
    b.clock += 4; b.w(0xE000, 1);
    b.clock += 4; b.w(0xE000, 0x80);  // ... are discarded by the reset
    CHECK_EQ(b.prg(0xC000), 30);      // mode 3 again: last bank fixed
    b.mmc1(0xE000, 2);                // and a fresh 5-write sequence is needed
    CHECK_EQ(b.prg(0x8000), 4);
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16});
    // The console's reset button: PRG mode 3 again, a partial sequence is dropped, banks are kept.
    b.mmc1(0xE000, 3);
    b.mmc1(0x8000, 0x08);          // PRG mode 2: $C000 switches
    CHECK_EQ(b.prg(0xC000), 6);
    b.clock += 4; b.w(0x8000, 1);  // a stray bit
    b.m->reset();
    CHECK_EQ(b.prg(0x8000), 6);    // mode 3: $8000 switches (bank 3 kept), last bank at $C000
    CHECK_EQ(b.prg(0xC000), 30);
    b.mmc1(0xE000, 2);             // a full sequence after the reset is not shifted by the stray bit
    CHECK_EQ(b.prg(0x8000), 4);
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16});
    // Two writes on consecutive CPU cycles (a read-modify-write instruction): only the first counts.
    b.clock += 4; b.w(0xE000, 1);       // bit0 = 1
    b.clock += 1; b.w(0xE000, 1);       // ignored (1 cycle later)
    b.clock += 4; b.w(0xE000, 0);
    b.clock += 4; b.w(0xE000, 0);
    b.clock += 4; b.w(0xE000, 0);
    b.clock += 4; b.w(0xE000, 0);       // 5th counted write: value = 0b00001
    CHECK_EQ(b.prg(0x8000), 2);         // bank 1 (if the duplicate had counted, it would be bank 3)
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 16, .prg_ram_k = 8});
    b.w(0x6000, 0x42);
    CHECK_EQ(b.prg(0x6000), 0x42);
    b.mmc1(0xE000, 0x10);          // bit 4: WRAM disabled
    CHECK_EQ(b.prg(0x6000), -1);
    b.w(0x6000, 0x99);
    b.mmc1(0xE000, 0x00);
    CHECK_EQ(b.prg(0x6000), 0x42);  // the write while disabled did nothing
  }
  {
    Board b({.mapper = 1, .prg16 = 16, .chr8 = 0, .submapper = 0, .prg_ram_k = 32, .chr_ram_k = 8});  // SXROM: 32 KB WRAM
    b.mmc1(0x8000, 0x0C);
    b.mmc1(0xA000, 0x00);
    b.w(0x6000, 0x11);
    b.mmc1(0xA000, 0x04);          // CHR 0 bits 2-3 pick the 8 KB WRAM bank
    CHECK_EQ(b.prg(0x6000), 0);
    b.w(0x6000, 0x22);
    b.mmc1(0xA000, 0x00);
    CHECK_EQ(b.prg(0x6000), 0x11);
    b.mmc1(0xA000, 0x04);
    CHECK_EQ(b.prg(0x6000), 0x22);
  }
  {
    Board b({.mapper = 1, .prg16 = 32, .chr8 = 0});  // SUROM: 512 KB, CHR 0 bit 4 = PRG A18
    b.mmc1(0xA000, 0x00);
    CHECK_EQ(b.prg(0x8000), 0);
    CHECK_EQ(b.prg(0xC000), 30);   // last bank of the *lower* 256 KB
    b.mmc1(0xA000, 0x10);
    CHECK_EQ(b.prg(0x8000), 32);
    CHECK_EQ(b.prg(0xC000), 62);   // last bank of the upper 256 KB
  }

  // ===== MMC3 (4) =====
  {
    Board b({.mapper = 4, .prg16 = 16, .chr8 = 16});
    CHECK_EQ(b.prg(0x8000), 0);
    CHECK_EQ(b.prg(0xA000), 1);
    CHECK_EQ(b.prg(0xC000), 30);
    CHECK_EQ(b.prg(0xE000), 31);
    b.w(0x8000, 6); b.w(0x8001, 5);
    b.w(0x8000, 7); b.w(0x8001, 9);
    CHECK_EQ(b.prg(0x8000), 5);
    CHECK_EQ(b.prg(0xA000), 9);
    b.w(0x8000, 0x46);             // PRG mode 1: $8000 and $C000 swap roles
    CHECK_EQ(b.prg(0x8000), 30);
    CHECK_EQ(b.prg(0xC000), 5);
    CHECK_EQ(b.prg(0xA000), 9);
    CHECK_EQ(b.prg(0xE000), 31);

    b.w(0x8000, 0x00); b.w(0x8001, 0x11);  // R0 (2 KB): low bit ignored
    b.w(0x8000, 0x01); b.w(0x8001, 0x20);
    b.w(0x8000, 0x02); b.w(0x8001, 0x30);
    b.w(0x8000, 0x03); b.w(0x8001, 0x31);
    b.w(0x8000, 0x04); b.w(0x8001, 0x32);
    b.w(0x8000, 0x05); b.w(0x8001, 0x33);
    CHECK_EQ(b.chr(0x0000), 16);
    CHECK_EQ(b.chr(0x0400), 17);
    CHECK_EQ(b.chr(0x0800), 32);
    CHECK_EQ(b.chr(0x0C00), 33);
    CHECK_EQ(b.chr(0x1000), 48);
    CHECK_EQ(b.chr(0x1400), 49);
    CHECK_EQ(b.chr(0x1800), 50);
    CHECK_EQ(b.chr(0x1C00), 51);
    b.w(0x8000, 0x80);             // CHR inversion: the two halves of the pattern space swap
    CHECK_EQ(b.chr(0x0000), 48);
    CHECK_EQ(b.chr(0x0C00), 51);
    CHECK_EQ(b.chr(0x1000), 16);
    CHECK_EQ(b.chr(0x1800), 32);

    b.w(0xA000, 0);
    CHECK_EQ(b.nametable_page(1), 1);   // vertical
    CHECK_EQ(b.nametable_page(2), 0);
    b.w(0xA000, 1);
    CHECK_EQ(b.nametable_page(1), 0);   // horizontal
    CHECK_EQ(b.nametable_page(2), 1);
  }
  {
    Board b({.mapper = 4, .prg16 = 8, .chr8 = 8, .four_screen = true});
    b.w(0xA000, 0);                     // ignored on four-screen boards
    for (unsigned t = 0; t < 4; ++t) CHECK_EQ(b.nametable_page(t), t);
  }
  {
    Board b({.mapper = 4, .prg16 = 8, .chr8 = 8});
    b.w(0x6000, 0x31);
    CHECK_EQ(b.prg(0x6000), 0x31);
    b.w(0xA001, 0x00);                  // chip disabled
    CHECK_EQ(b.prg(0x6000), -1);
    b.w(0xA001, 0xC0);                  // enabled + write-protected
    b.w(0x6000, 0x99);
    CHECK_EQ(b.prg(0x6000), 0x31);
    b.w(0xA001, 0x80);
    b.w(0x6000, 0x99);
    CHECK_EQ(b.prg(0x6000), 0x99);
  }
  {
    // IRQ counter: clocked by filtered A12 rising edges.
    Board b({.mapper = 4, .prg16 = 8, .chr8 = 8});
    u64 t = 1000;
    b.w(0xC000, 2);   // latch = 2
    b.w(0xC001, 0);   // reload
    b.w(0xE001, 0);   // enable
    b.a12_pulse(40, t);
    CHECK(!b.m->irq_line());   // clock 1: counter <- 2
    b.a12_pulse(40, t);
    CHECK(!b.m->irq_line());   // clock 2: 1
    b.a12_pulse(5, t);         // a rise after only 5 dots low is a glitch and is ignored
    CHECK(!b.m->irq_line());
    b.a12_pulse(40, t);
    CHECK(b.m->irq_line());    // clock 3: counter reaches 0 -> IRQ
    b.w(0xE000, 0);            // acknowledge + disable
    CHECK(!b.m->irq_line());
    b.a12_pulse(40, t);
    b.a12_pulse(40, t);
    CHECK(!b.m->irq_line());   // disabled: counting continues silently, no IRQ
  }
  {
    // The two revisions differ when the latch is 0 and no reload is pending.
    for (int old_irq = 0; old_irq < 2; ++old_irq) {
      MapperOptions opt;
      opt.mmc3_old_irq = old_irq != 0;
      Board b({.mapper = 4, .prg16 = 8, .chr8 = 8}, opt);
      u64 t = 1000;
      b.w(0xC000, 0);
      b.w(0xC001, 0);
      b.w(0xE001, 0);
      b.a12_pulse(40, t);
      CHECK(b.m->irq_line());      // reload to 0 with the reload flag set: both revisions fire
      b.w(0xE000, 0);
      b.w(0xE001, 0);
      b.a12_pulse(40, t);          // counter is 0, no reload pending
      CHECK_EQ(b.m->irq_line(), old_irq ? 0 : 1);  // revision B fires again; the original does not
    }
  }

  // ===== TxSROM (118): nametable pages come from CHR register bit 7 =====
  {
    Board b({.mapper = 118, .prg16 = 8, .chr8 = 8});
    b.w(0x8000, 0); b.w(0x8001, 0x90);   // R0 (covers $0000-$07FF): bit 7 set, bank 0x10
    b.w(0x8000, 1); b.w(0x8001, 0x20);   // R1 ($0800-$0FFF): bit 7 clear
    CHECK_EQ(b.nametable_page(0), 1);
    CHECK_EQ(b.nametable_page(1), 1);
    CHECK_EQ(b.nametable_page(2), 0);
    CHECK_EQ(b.nametable_page(3), 0);
    CHECK_EQ(b.chr(0x0000), 16);         // bit 7 is not part of the bank number
    b.w(0x8000, 0x80);                   // inverted CHR: nametables now follow R2-R5
    b.w(0x8000, 0x82); b.w(0x8001, 0x80);
    b.w(0x8000, 0x83); b.w(0x8001, 0x00);
    b.w(0x8000, 0x84); b.w(0x8001, 0x00);
    b.w(0x8000, 0x85); b.w(0x8001, 0x80);
    CHECK_EQ(b.nametable_page(0), 1);
    CHECK_EQ(b.nametable_page(1), 0);
    CHECK_EQ(b.nametable_page(2), 0);
    CHECK_EQ(b.nametable_page(3), 1);
  }

  // ===== MMC2 (9) and MMC4 (10): CHR latches =====
  {
    Board b({.mapper = 9, .prg16 = 8, .chr8 = 8});
    b.w(0xA000, 3);
    CHECK_EQ(b.prg(0x8000), 3);
    CHECK_EQ(b.prg(0xA000), 13);   // last three 8 KB banks are fixed
    CHECK_EQ(b.prg(0xC000), 14);
    CHECK_EQ(b.prg(0xE000), 15);
    b.w(0xB000, 2); b.w(0xC000, 5); b.w(0xD000, 7); b.w(0xE000, 9);
    CHECK_EQ(b.chr(0x0000), 20);   // both latches start in the FE state: left uses $C000's bank 5
    CHECK_EQ(b.chr(0x1000), 36);   // right uses $E000's bank 9
    CHECK_EQ(b.chr(0x0FD8), 23);   // this fetch still uses the old bank ...
    CHECK_EQ(b.chr(0x0000), 8);    // ... and the next one the new ($B000, bank 2 -> blocks 8..11)
    CHECK_EQ(b.chr(0x0FDC), 11);   // MMC2's left side reacts to the exact address $0FD8 only
    CHECK_EQ(b.chr(0x0000), 8);    // (still FD)
    CHECK_EQ(b.chr(0x0FE8), 11);
    CHECK_EQ(b.chr(0x0000), 20);   // back to FE
    CHECK_EQ(b.chr(0x0FD9), 23);   // another row of tile $FD on the left: no effect on the MMC2
    CHECK_EQ(b.chr(0x0000), 20);
    CHECK_EQ(b.chr(0x1FDC), 39);   // the right side reacts to $1FD8-$1FDF
    CHECK_EQ(b.chr(0x1000), 28);   // now $D000's bank 7 -> blocks 28..31
    CHECK_EQ(b.chr(0x1FEF), 31);
    CHECK_EQ(b.chr(0x1000), 36);
    b.w(0xF000, 1);
    CHECK_EQ(b.nametable_page(1), 0);   // horizontal
    b.w(0xF000, 0);
    CHECK_EQ(b.nametable_page(1), 1);   // vertical
  }
  {
    Board b({.mapper = 10, .prg16 = 8, .chr8 = 8});
    b.w(0xA000, 3);
    CHECK_EQ(b.prg(0x8000), 6);    // 16 KB bank 3
    CHECK_EQ(b.prg(0xC000), 14);   // last 16 KB fixed
    b.w(0xB000, 2); b.w(0xC000, 5);
    CHECK_EQ(b.chr(0x0FDC), 23);   // the MMC4 reacts to any row of tile $FD on the left too
    CHECK_EQ(b.chr(0x0000), 8);
    b.w(0x6000, 0x5A);             // 8 KB PRG RAM
    CHECK_EQ(b.prg(0x6000), 0x5A);
  }

  // ===== Sunsoft FME-7 (69) =====
  {
    Board b({.mapper = 69, .prg16 = 8, .chr8 = 2});
    b.w(0x8000, 9);  b.w(0xA000, 3);
    b.w(0x8000, 10); b.w(0xA000, 4);
    b.w(0x8000, 11); b.w(0xA000, 5);
    CHECK_EQ(b.prg(0x8000), 3);
    CHECK_EQ(b.prg(0xA000), 4);
    CHECK_EQ(b.prg(0xC000), 5);
    CHECK_EQ(b.prg(0xE000), 15);
    b.w(0x8000, 3); b.w(0xA000, 7);
    CHECK_EQ(b.chr(0x0C00), 7);
    b.w(0x8000, 8); b.w(0xA000, 0x02);   // $6000-$7FFF: ROM bank 2
    CHECK_EQ(b.prg(0x6000), 2);
    b.w(0x8000, 8); b.w(0xA000, 0xC0);   // RAM, enabled
    b.w(0x6000, 0x3C);
    CHECK_EQ(b.prg(0x6000), 0x3C);
    b.w(0x8000, 8); b.w(0xA000, 0x40);   // RAM selected but disabled: open bus ...
    CHECK_EQ(b.prg(0x6000), -1);
    b.w(0x6000, 0x99);                   // ... and not writable
    b.w(0x8000, 8); b.w(0xA000, 0xC0);
    CHECK_EQ(b.prg(0x6000), 0x3C);
    b.w(0x8000, 12);
    for (int m = 0; m < 4; ++m) {
      b.w(0xA000, static_cast<u8>(m));
      const unsigned expect = m == 0 ? 1 : m == 1 ? 0 : m == 2 ? 0 : 1;  // table 1: V -> 1, H -> 0, single low -> 0, high -> 1
      CHECK_EQ(b.nametable_page(1), expect);
    }
    // IRQ: counts CPU cycles down and fires when it wraps below zero.
    b.w(0x8000, 14); b.w(0xA000, 2);
    b.w(0x8000, 15); b.w(0xA000, 0);
    b.w(0x8000, 13); b.w(0xA000, 0x81);  // counter enabled, IRQ enabled
    b.m->cpu_cycle();                    // 2 -> 1
    b.m->cpu_cycle();                    // 1 -> 0
    CHECK(!b.m->irq_line());
    b.m->cpu_cycle();                    // 0 -> $FFFF: IRQ
    CHECK(b.m->irq_line());
    b.w(0x8000, 13); b.w(0xA000, 0x81);  // writing the control register acknowledges
    CHECK(!b.m->irq_line());
    b.w(0x8000, 14); b.w(0xA000, 0);
    b.w(0x8000, 15); b.w(0xA000, 0);
    b.w(0x8000, 13); b.w(0xA000, 0x80);  // counter on, IRQ off: no interrupt
    b.m->cpu_cycle();
    b.m->cpu_cycle();
    CHECK(!b.m->irq_line());
    // The two counter bytes are written separately: high first, then low, gives $0102.
    b.w(0x8000, 15); b.w(0xA000, 1);
    b.w(0x8000, 14); b.w(0xA000, 2);
    b.w(0x8000, 13); b.w(0xA000, 0x81);
    for (int i = 0; i < 0x102; ++i) b.m->cpu_cycle();
    CHECK(!b.m->irq_line());             // at 0
    b.m->cpu_cycle();
    CHECK(b.m->irq_line());              // wrapped after $103 cycles
    // IRQ enabled but counter stopped: nothing happens.
    b.w(0x8000, 14); b.w(0xA000, 1);
    b.w(0x8000, 15); b.w(0xA000, 0);
    b.w(0x8000, 13); b.w(0xA000, 0x01);
    for (int i = 0; i < 10; ++i) b.m->cpu_cycle();
    CHECK(!b.m->irq_line());
  }
  {
    Board b({.mapper = 69, .prg16 = 32, .chr8 = 2});  // 512 KB: the $6000 ROM bank uses 6 bits
    b.w(0x8000, 8); b.w(0xA000, 0x22);
    CHECK_EQ(b.prg(0x6000), 34);
  }

  // ===== Action 53 (28) =====
  {
    Board b({.mapper = 28, .prg16 = 32, .chr8 = 0, .chr_ram_k = 32});
    auto reg = [&](u8 r, u8 v) {
      b.w(0x5000, r);
      b.w(0x8000, v);
    };
    CHECK_EQ(b.prg(0xE000), 63);   // power-on: the reset vector's bank is reachable
    reg(0x80, 0x00);               // 32 KB mode, smallest game window
    reg(0x81, 3);                  // outer bank 3 -> 16 KB banks 6,7
    CHECK_EQ(b.prg(0x8000), 12);
    CHECK_EQ(b.prg(0xC000), 14);
    reg(0x80, 0x10);               // 32 KB mode, 64 KB window: inner bank picks one of two 32 KB blocks
    reg(0x81, 0);
    reg(0x01, 1);
    CHECK_EQ(b.prg(0x8000), 4);    // 16 KB banks 2,3
    CHECK_EQ(b.prg(0xC000), 6);
    reg(0x80, 0x0C);               // top-fixed 16 KB mode, window 32 KB
    reg(0x81, 2);                  // outb = 4
    reg(0x01, 1);
    CHECK_EQ(b.prg(0x8000), 10);   // lo = (4 & ~1) | (1 & 1) = 5
    CHECK_EQ(b.prg(0xC000), 10);   // hi = 4 | 1 = 5
    reg(0x80, 0x38);               // bottom-fixed 16 KB mode, 256 KB window
    reg(0x81, 1);                  // outb = 2
    reg(0x01, 9);
    CHECK_EQ(b.prg(0x8000), 4);    // lo = 2
    CHECK_EQ(b.prg(0xC000), 18);   // hi = (2 & ~15) | 9 = 9
    reg(0x00, 2);
    b.m->ppu_write(0x0010, 0x66);  // CHR RAM bank 2
    reg(0x00, 0);
    CHECK_EQ(b.chr(0x0010), 0);
    reg(0x00, 2);
    CHECK_EQ(b.chr(0x0010), 0x66);
    reg(0x80, 0x02);
    CHECK_EQ(b.nametable_page(1), 1);   // vertical
    reg(0x80, 0x03);
    CHECK_EQ(b.nametable_page(1), 0);   // horizontal
    reg(0x80, 0x00);
    CHECK_EQ(b.nametable_page(3), 0);   // single screen, page from mode bit 0
    reg(0x80, 0x01);
    CHECK_EQ(b.nametable_page(3), 1);
    reg(0x80, 0x00);
    reg(0x01, 0x10);                    // bit 4 of an inner-bank write flips the screen in these modes
    CHECK_EQ(b.nametable_page(3), 1);
  }

  // ===== every mapper's registers survive a save state =====
  {
    struct Case {
      Spec spec;
      std::vector<std::pair<u16, u8>> writes;
      int clocks = 0;  // IRQ-counter clocks before the save and again after it (A12 rises or CPU cycles)
    };
    const std::vector<Case> cases = {
        {{.mapper = 2, .prg16 = 8, .chr8 = 0}, {{0x8000, 3}}},
        {{.mapper = 3, .prg16 = 2, .chr8 = 4}, {{0x8000, 2}}},
        {{.mapper = 7, .prg16 = 8, .chr8 = 0}, {{0x8000, 0x12}}},
        {{.mapper = 11, .prg16 = 4, .chr8 = 4}, {{0x8000, 0x21}}},
        {{.mapper = 34, .prg16 = 8, .chr8 = 4}, {{0x7FFD, 1}, {0x7FFE, 5}, {0x7FFF, 9}, {0x6000, 0x77}}},
        {{.mapper = 66, .prg16 = 4, .chr8 = 4}, {{0x8000, 0x12}}},
        {{.mapper = 78, .prg16 = 8, .chr8 = 8, .submapper = 3}, {{0x8000, 0x3D}}},
        {{.mapper = 180, .prg16 = 8, .chr8 = 0}, {{0x8000, 3}}},
        {{.mapper = 4, .prg16 = 16, .chr8 = 16},
         {{0x8000, 6}, {0x8001, 5}, {0x8000, 0x82}, {0x8001, 0x33}, {0xA000, 1}, {0x6000, 0x31}, {0xC000, 7}, {0xC001, 0}, {0xE001, 0}},
         3},  // saved with the counter mid-count
        {{.mapper = 118, .prg16 = 8, .chr8 = 8}, {{0x8000, 0}, {0x8001, 0x90}}},
        {{.mapper = 9, .prg16 = 8, .chr8 = 8}, {{0xA000, 3}, {0xB000, 2}, {0xC000, 5}, {0xF000, 1}}},
        {{.mapper = 10, .prg16 = 8, .chr8 = 8}, {{0xA000, 3}, {0xD000, 7}, {0x6000, 0x5A}}},
        {{.mapper = 69, .prg16 = 8, .chr8 = 2},
         {{0x8000, 9}, {0xA000, 3}, {0x8000, 5}, {0xA000, 6}, {0x8000, 12}, {0xA000, 1}, {0x8000, 14}, {0xA000, 9}, {0x8000, 13}, {0xA000, 0x81}},
         12},  // saved with the IRQ line already raised
        {{.mapper = 28, .prg16 = 32, .chr8 = 0, .chr_ram_k = 32},
         {{0x5000, 0x80}, {0x8000, 0x2E}, {0x5000, 0x81}, {0x8000, 5}, {0x5000, 0x01}, {0x8000, 3}}},
    };
    for (const Case& c : cases) {
      Board a(c.spec), b(c.spec);
      for (const auto& [addr, v] : c.writes) {
        a.clock += 4;
        a.w(addr, v);
      }
      a.m->ppu_write(0x0100, 0x6B);  // (RAM-CHR boards keep it; ROM boards ignore it)
      u64 ta = 1000;
      auto clock_irq = [&](Board& x, u64& t) {
        if (x.m->wants_cpu_cycles()) x.m->cpu_cycle();
        else x.a12_pulse(40, t);
      };
      for (int i = 0; i < c.clocks; ++i) clock_irq(a, ta);
      std::vector<u8> state;
      {
        Archive ar(state, Archive::Mode::Save);
        a.m->serialize(ar);
      }
      Archive ar(state, Archive::Mode::Load);
      b.m->serialize(ar);
      CHECK(ar.ok());
      CHECK_EQ(ar.remaining(), 0);
      bool same = true;
      for (unsigned addr = 0x6000; addr < 0x10000; addr += 0x100) same &= a.prg(static_cast<u16>(addr)) == b.prg(static_cast<u16>(addr));
      for (unsigned addr = 0; addr < 0x2000; addr += 0x100) same &= a.chr(static_cast<u16>(addr)) == b.chr(static_cast<u16>(addr));
      for (unsigned t = 0; t < 4; ++t) same &= a.m->nametable_page(t) == b.m->nametable_page(t);
      same &= a.m->irq_line() == b.m->irq_line();
      u64 tb = ta;  // continue both from the same PPU time
      for (int i = 0; i < c.clocks * 4; ++i) {  // and they keep counting the same way
        clock_irq(a, ta);
        clock_irq(b, tb);
        same &= a.m->irq_line() == b.m->irq_line();
      }
      if (!same) std::fprintf(stderr, "state mismatch for mapper %d (%s)\n", c.spec.mapper, a.m->name());
      CHECK(same);
    }
  }
  return test_exit_code("mapper_test");
}
