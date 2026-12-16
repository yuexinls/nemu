// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The 5A22 system against the documented hardware numbers (anomie's timing
// notes, fullsnes): frame and line lengths, access speeds, DRAM refresh, NMI
// and IRQ positions, DMA cost and transfers, HDMA tables, the multiply/divide
// unit, auto-joypad and serial joypad reads, open bus, the WRAM port, the
// cartridge header detection, PAL, and save states. Each test builds a small
// LoROM program by hand.
#include <chrono>
#include <memory>
#include <optional>
#include <cstdio>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {

// A 128 KiB LoROM image: code at $00:8000, vectors pointing into it.
struct RomBuilder {
  std::vector<u8> rom = std::vector<u8>(0x20000, 0x00);
  u32 at = 0;  // ROM offset of the next byte
  explicit RomBuilder(bool fast = false, u8 country = 0x01) {
    const char title[] = "NEMU SYSTEM TEST     ";
    for (int i = 0; i < 21; ++i) rom[0x7FC0 + i] = u8(title[i]);
    rom[0x7FD5] = fast ? 0x30 : 0x20;
    rom[0x7FD7] = 0x07;  // 128 KiB
    rom[0x7FD9] = country;
    rom[0x7FDC] = 0xFF;  // checksum complement / checksum: FFFF + 0000
    rom[0x7FDD] = 0xFF;
    vector(0x7FFC, 0x8000);  // reset
    vector(0x7FEA, 0x9000);  // NMI (native)
    vector(0x7FEE, 0x9100);  // IRQ (native)
    vector(0x7FFE, 0x9100);  // IRQ (emulation)
    org(0x9000);
    emit({0x40});  // NMI: RTI
    org(0x9100);
    emit({0xAD, 0x11, 0x42, 0x40});  // IRQ: LDA $4211 (acknowledge); RTI
    org(0x8000);
  }
  void vector(u32 offset, u16 target) {
    rom[offset] = u8(target);
    rom[offset + 1] = u8(target >> 8);
  }
  void org(u16 addr) { at = addr - 0x8000u; }
  void emit(std::initializer_list<u8> bytes) {
    for (u8 b : bytes) rom[at++] = b;
  }
  // Native mode, 8-bit A, 16-bit X/Y: CLC; XCE; REP #$10; SEP #$20
  void native() { emit({0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20}); }
  void sta(u16 addr, u8 value) { emit({0xA9, value, 0x8D, u8(addr), u8(addr >> 8)}); }  // LDA #v; STA a
  void loop() { emit({0x80, 0xFE}); }  // BRA *
};

std::unique_ptr<Snes> boot(const RomBuilder& b, std::optional<Region> region = std::nullopt) {
  auto snes = std::make_unique<Snes>();
  std::string error;
  CHECK(snes->load(b.rom, error, region));
  return snes;
}

// Steps until the CPU is at `pc` (bank 0); false after `limit` steps.
bool run_to(Snes& s, u16 pc, int limit = 2'000'000) {
  for (int i = 0; i < limit; ++i) {
    if (s.cpu().core().regs().pc == pc) return true;
    s.cpu().core().step();
  }
  return false;
}

}  // namespace

int main() {
  {  // Header detection: LoROM/HiROM, FastROM, region, title, SRAM size, copier header
    RomBuilder b(true, 0x02);
    b.rom[0x7FD8] = 0x03;  // 8 KiB SRAM
    std::vector<u8> with_copier(512, 0);
    with_copier.insert(with_copier.end(), b.rom.begin(), b.rom.end());
    Cartridge cart;
    std::string error;
    CHECK(cart.load(with_copier, error));
    CHECK(cart.map() == Cartridge::Map::LoRom && cart.fast_rom() && cart.region() == Region::Pal);
    CHECK(cart.title() == "NEMU SYSTEM TEST" && cart.sram().size() == 8192 && cart.rom().size() == 0x20000);
    // The same program as HiROM: header at $FFC0, reset vector in bank 0's upper half.
    std::vector<u8> hi(0x20000, 0);
    for (int i = 0; i < 0x40; ++i) hi[0xFFC0 + i] = b.rom[0x7FC0 + i];
    hi[0xFFD5] = 0x21;
    hi[0xFFD8] = 0;
    hi[0x8000] = 0x78;  // SEI at the reset vector
    Cartridge hicart;
    CHECK(hicart.load(hi, error) && hicart.map() == Cartridge::Map::HiRom);
    u8 v = 0;
    CHECK(hicart.read(0xC08000, v) && v == 0x78);  // banks $C0+: linear
    CHECK(hicart.read(0x008000, v) && v == 0x78);  // bank 0 upper half: the same 64 KiB
    CHECK(!hicart.read(0x000000, v));             // bank 0 lower half: not the cartridge
  }

  {  // Frame and line lengths, NTSC: 262 lines of 1364 clocks, one 1360-clock line on odd fields
    RomBuilder b;
    b.loop();
    auto s = boot(b);
    Cpu& cpu = s->cpu();
    s->run_frame();  // (to a frame boundary)
    const u64 f0 = cpu.clock();
    s->run_frame();
    s->run_frame();
    const u64 f2 = cpu.clock();
    const u64 two = f2 - f0;  // one even and one odd field
    CHECK(two >= 2 * 262 * 1364 - 4 - 16 && two <= 2 * 262 * 1364 - 4 + 16);
    CHECK(cpu.lines_per_frame() == 262);
  }

  {  // PAL: 312 lines (21.28 MHz), STAT78 says PAL
    RomBuilder b(false, 0x02);
    b.loop();
    auto s = boot(b);
    CHECK(s->region() == Region::Pal);
    s->run_frame();
    const u64 f0 = s->cpu().clock();
    s->run_frame();
    const u64 f1 = s->cpu().clock();
    CHECK(f1 - f0 >= 312 * 1364 - 16 && f1 - f0 <= 312 * 1364 + 16);
    CHECK(s->read_b(0x3F, 0) & 0x10);
    auto ntsc = boot(b, Region::Ntsc);  // a forced region
    CHECK(ntsc->region() == Region::Ntsc && !(ntsc->read_b(0x3F, 0) & 0x10));
  }

  {  // Access speeds: NOP from SlowROM = 8 (fetch) + 6 (internal); FastROM = 6 + 6;
     // one DRAM refresh (40 clocks) per line.
    RomBuilder b;
    b.native();
    b.sta(0x420D, 1);                    // MEMSEL: FastROM
    b.emit({0x5C, 0x00, 0xA0, 0x80});    // JML $80:A000
    b.org(0x8100);
    for (int i = 0; i < 64; ++i) b.emit({0xEA});
    b.org(0xA000);                        // (bank $80 mirrors the ROM)
    for (int i = 0; i < 2000; ++i) b.emit({0xEA});
    auto s = boot(b);
    CHECK(run_to(*s, 0xA000));
    int fast = 0, refresh = 0, other = 0;
    for (int i = 0; i < 1500; ++i) {
      const u64 c = s->cpu().clock();
      s->cpu().core().step();
      const u64 d = s->cpu().clock() - c;
      if (d == 12) ++fast;
      else if (d == 52) ++refresh;
      else ++other;
    }
    CHECK(other == 0);
    // 1500 NOPs x 12 clocks = 18000 clocks: 13 or 14 lines, one refresh each.
    CHECK(refresh >= 13 && refresh <= 14);
    CHECK(fast + refresh == 1500);
    // SlowROM: the same NOPs in bank 0.
    RomBuilder slow;
    for (int i = 0; i < 100; ++i) slow.emit({0xEA});
    auto t = boot(slow);
    t->cpu().core().step();
    const u64 c = t->cpu().clock();
    t->cpu().core().step();
    CHECK(t->cpu().clock() - c == 14 || t->cpu().clock() - c == 54);
  }

  {  // NMI: at the start of line 225 when enabled; RDNMI set then, cleared by reading
    RomBuilder b;
    b.native();
    b.emit({0xAD, 0x10, 0x42});  // LDA $4210 (clear a flag left from power-on)
    b.sta(0x4200, 0x80);
    b.loop();
    auto s = boot(b);
    CHECK(run_to(*s, 0x9000));
    std::printf("NMI handler entered at V=%d H=%d\n", s->cpu().vcounter(), s->cpu().hcounter());
    CHECK(s->cpu().vcounter() == 225);
    // (2, then the instruction in progress, then ~62 clocks of interrupt sequence:
    // a dummy fetch, an internal cycle, 4 pushes and 2 vector reads)
    CHECK(s->cpu().hcounter() >= 2 + 62 && s->cpu().hcounter() < 2 + 62 + 30);
    CHECK(s->cpu().io_read(0x4210) & 0x80);
    CHECK(!(s->cpu().io_read(0x4210) & 0x80));  // read clears it
    CHECK(s->cpu().io_read(0x4212) & 0x80);     // HVBJOY: in vblank
  }

  {  // V IRQ at VTIME (10 clocks into the line); H IRQ at HTIME (dot x 4 + 10)
    RomBuilder b;
    b.native();
    b.sta(0x4209, 100);  // VTIME = 100
    b.sta(0x420A, 0);
    b.sta(0x4200, 0x20);  // V IRQ
    b.emit({0x58});       // CLI
    b.loop();
    auto s = boot(b);
    CHECK(run_to(*s, 0x9100));
    std::printf("V IRQ handler entered at V=%d H=%d\n", s->cpu().vcounter(), s->cpu().hcounter());
    CHECK(s->cpu().vcounter() == 100);
    CHECK(s->cpu().hcounter() >= 10 + 62 && s->cpu().hcounter() < 10 + 62 + 30);
    CHECK(s->cpu().io_read(0x4211) & 0x80);  // TIMEUP set (the handler has not read it yet)
    CHECK(!(s->cpu().io_read(0x4211) & 0x80));

    RomBuilder h;
    h.native();
    h.sta(0x4207, 200);  // HTIME = 200 dots
    h.sta(0x4208, 0);
    h.sta(0x4209, 50);
    h.sta(0x420A, 0);
    h.sta(0x4200, 0x30);  // H and V: at (200, 50) only
    h.emit({0x58});
    h.loop();
    auto t = boot(h);
    CHECK(run_to(*t, 0x9100));
    std::printf("H IRQ handler entered at V=%d H=%d\n", t->cpu().vcounter(), t->cpu().hcounter());
    CHECK(t->cpu().vcounter() == 50);
    CHECK(t->cpu().hcounter() >= 810 + 62 && t->cpu().hcounter() < 810 + 62 + 30);
  }

  {  // DMA: 8 clocks per byte + 8 per channel + 8 to start (+ grid sync); OAM and VRAM get the data
    RomBuilder b;
    b.native();
    b.emit({0x9C, 0x02, 0x21, 0x9C, 0x03, 0x21});  // STZ $2102; STZ $2103 (OAM address 0)
    b.sta(0x4300, 0x00);                            // mode 0, A to B
    b.sta(0x4301, 0x04);                            // B: $2104 OAMDATA
    b.emit({0xA2, 0x00, 0xB0, 0x8E, 0x02, 0x43});  // LDX #$B000; STX $4302
    b.sta(0x4304, 0x00);
    b.emit({0xA2, 0x80, 0x00, 0x8E, 0x05, 0x43});  // LDX #128; STX $4305
    b.sta(0x420B, 0x01);
    const u16 after = u16(0x8000 + b.at);
    b.emit({0xEA, 0xEA});
    b.loop();
    for (int i = 0; i < 128; ++i) b.rom[0x3000 + i] = u8(i * 3 + 1);
    auto s = boot(b);
    CHECK(run_to(*s, after));
    const u64 c = s->cpu().clock();
    s->cpu().core().step();  // the NOP during which the DMA starts (after one CPU cycle)
    const u64 spent = s->cpu().clock() - c - 14;
    CHECK(spent >= 8 + 8 + 128 * 8 && spent <= 8 + 8 + 128 * 8 + 7 + 8 + 40);  // (+ sync, + refresh)
    bool same = true;
    for (int i = 0; i < 128; ++i) same &= s->ppu().oam()[i] == u8(i * 3 + 1);
    CHECK(same);
    CHECK(s->cpu().io_read(0x4305) == 0 && s->cpu().io_read(0x4306) == 0);  // DAS counts to 0
    CHECK(s->cpu().io_read(0x4302) == 0x80 && s->cpu().io_read(0x4303) == 0xB0);  // A1T advanced
  }

  {  // DMA mode 1 into VRAM (forced blank), with the word increment; B to A back into WRAM
    RomBuilder b;
    b.native();
    b.sta(0x2115, 0x80);                            // VMAIN: increment after the high byte
    b.emit({0xA2, 0x00, 0x10, 0x8E, 0x16, 0x21});  // VMADD = $1000
    b.sta(0x4300, 0x01);                            // mode 1: $2118, $2119
    b.sta(0x4301, 0x18);
    b.emit({0xA2, 0x00, 0xB0, 0x8E, 0x02, 0x43});
    b.sta(0x4304, 0x00);
    b.emit({0xA2, 0x40, 0x00, 0x8E, 0x05, 0x43});  // 64 bytes = 32 words
    b.sta(0x420B, 0x01);
    // Read them back: VMADD again, then one dummy read (the prefetch refills from
    // the address before it increments, so a block read starts with a duplicate),
    // then mode 1 B to A: $2139/$213A -> $7E:2000
    b.emit({0xA2, 0x00, 0x10, 0x8E, 0x16, 0x21});
    b.emit({0xAD, 0x39, 0x21, 0xAD, 0x3A, 0x21});  // LDA $2139; LDA $213A
    b.sta(0x4310, 0x81);
    b.sta(0x4311, 0x39);
    b.emit({0xA2, 0x00, 0x20, 0x8E, 0x12, 0x43});
    b.sta(0x4314, 0x7E);
    b.emit({0xA2, 0x40, 0x00, 0x8E, 0x15, 0x43});
    b.sta(0x420B, 0x02);
    b.emit({0xEA, 0xEA});
    b.loop();
    for (int i = 0; i < 64; ++i) b.rom[0x3000 + i] = u8(0xA0 + i);
    auto s = boot(b);
    s->run_frame();
    bool vram = true, back = true;
    for (int i = 0; i < 32; ++i) vram &= s->ppu().vram()[0x1000 + i] == u16((0xA0 + 2 * i) | (0xA1 + 2 * i) << 8);
    for (int i = 0; i < 64; ++i) back &= s->wram()[0x2000 + i] == u8(0xA0 + i);
    CHECK(vram);
    CHECK(back);
  }

  {  // HDMA: tables (repeat/non-repeat, indirect) run once a line on visible lines, from the next frame
    RomBuilder b;
    b.native();
    b.emit({0xA2, 0x00, 0x10, 0x8E, 0x81, 0x21});  // WMADD = $7E:1000 (+ $2183 below)
    b.sta(0x2183, 0x00);
    // Channel 1: direct, mode 0 -> $2180 (WMDATA), table at $00:B000
    b.sta(0x4310, 0x00);
    b.sta(0x4311, 0x80);
    b.emit({0xA2, 0x00, 0xB0, 0x8E, 0x12, 0x43});
    b.sta(0x4314, 0x00);
    // Channel 2: indirect, mode 0 -> $2180, table at $00:B100, data bank $00
    b.sta(0x4320, 0x40);
    b.sta(0x4321, 0x80);
    b.emit({0xA2, 0x00, 0xB1, 0x8E, 0x22, 0x43});
    b.sta(0x4324, 0x00);
    b.sta(0x4327, 0x00);
    b.emit({0xAD, 0x12, 0x42, 0x10, 0xFB});  // wait for vblank (LDA $4212; BPL): HDMAEN is set then,
    b.sta(0x420C, 0x06);                      // as games do (mid-frame, unset-up channels run garbage)
    b.loop();
    // Channel 1: 2 lines non-repeat (one write: 11), 3 lines repeat (21 22 23), end.
    const u8 table1[] = {0x02, 0x11, 0x83, 0x21, 0x22, 0x23, 0x00};
    for (size_t i = 0; i < sizeof table1; ++i) b.rom[0x3000 + i] = table1[i];
    // Channel 2: 1 line non-repeat from $00:B200 (one byte: 77), end.
    const u8 table2[] = {0x01, 0x00, 0xB2, 0x00};
    for (size_t i = 0; i < sizeof table2; ++i) b.rom[0x3100 + i] = table2[i];
    b.rom[0x3200] = 0x77;
    auto s = boot(b);
    s->run_frame();  // (HDMAEN written in this frame's vblank)
    s->run_frame();  // one frame of HDMA
    const auto& w = s->wram();
    // Line 0: ch1 11, ch2 77; line 1: -; line 2: 21; line 3: 22; line 4: 23.
    CHECK(w[0x1000] == 0x11 && w[0x1001] == 0x77 && w[0x1002] == 0x21 && w[0x1003] == 0x22 && w[0x1004] == 0x23);
    CHECK(w[0x1005] == 0x55);  // nothing more this frame
    s->run_frame();
    CHECK(w[0x1005] == 0x11 && w[0x1009] == 0x23 && w[0x100A] == 0x55);  // again next frame
  }

  {  // Multiply (8 cycles) and divide (16): results, and dividing by zero
    RomBuilder b;
    b.native();
    b.sta(0x4202, 200);
    b.sta(0x4203, 100);  // 20000
    for (int i = 0; i < 8; ++i) b.emit({0xEA});
    b.emit({0xAE, 0x16, 0x42, 0x86, 0x00});  // LDX $4216; STX $00
    b.emit({0xAE, 0x14, 0x42, 0x86, 0x02});  // LDX $4214; STX $02 (RDDIV after a product: WRMPYB)
    b.emit({0xA2, 0x39, 0x30, 0x8E, 0x04, 0x42});  // WRDIVA = 12345
    b.sta(0x4206, 100);                              // / 100
    for (int i = 0; i < 16; ++i) b.emit({0xEA});
    b.emit({0xAE, 0x14, 0x42, 0x86, 0x04, 0xAE, 0x16, 0x42, 0x86, 0x06});
    b.emit({0xA2, 0xD2, 0x04, 0x8E, 0x04, 0x42});  // 1234 / 0
    b.sta(0x4206, 0);
    for (int i = 0; i < 16; ++i) b.emit({0xEA});
    b.emit({0xAE, 0x14, 0x42, 0x86, 0x08, 0xAE, 0x16, 0x42, 0x86, 0x0A});
    b.loop();
    auto s = boot(b);
    s->run_frame();
    auto word = [&](int a) { return s->wram()[a] | s->wram()[a + 1] << 8; };
    CHECK_EQ(word(0), 20000);
    CHECK_EQ(word(2), 100);
    CHECK_EQ(word(4), 123);
    CHECK_EQ(word(6), 45);
    CHECK_EQ(word(8), 0xFFFF);  // quotient
    CHECK_EQ(word(10), 1234);   // remainder: the dividend
  }

  {  // Auto-joypad: from line 225, 4224 clocks (33 x 128) busy, then JOY1 = the pad
    RomBuilder b;
    b.native();
    b.sta(0x4200, 0x01);
    b.loop();
    auto s = boot(b);
    s->cpu().pad(0).buttons = 0x8080;  // B and A
    s->run_frame();
    CHECK(s->cpu().io_read(0x4218) == 0x80 && s->cpu().io_read(0x4219) == 0x80);
    CHECK(s->cpu().io_read(0x421A) == 0 && s->cpu().io_read(0x421B) == 0);
    // Measure the busy flag.
    while (!(s->cpu().io_read(0x4212) & 1)) s->cpu().core().step();
    CHECK(s->cpu().vcounter() == 225);
    const u64 start = s->cpu().clock();
    while (s->cpu().io_read(0x4212) & 1) s->cpu().core().step();
    const u64 busy = s->cpu().clock() - start;
    std::printf("auto-joypad busy for %llu clocks\n", (unsigned long long)busy);
    CHECK(busy >= 4224 - 64 && busy <= 4224 + 64);  // (stepped a CPU cycle at a time)
  }

  {  // Serial joypad reads ($4016): latch, then B Y Select Start Up Down Left Right A X L R, then 1s
    RomBuilder b;
    b.loop();
    auto s = boot(b);
    s->cpu().pad(0).buttons = 0b1010'0000'1100'0000;  // B, Select, A, X
    s->cpu().io_write(0x4016, 1);
    s->cpu().io_write(0x4016, 0);
    u16 bits = 0;
    for (int i = 0; i < 16; ++i) bits = u16(bits << 1 | (s->cpu().io_read(0x4016) & 1));
    CHECK(bits == 0b1010'0000'1100'0000);
    CHECK((s->cpu().io_read(0x4016) & 1) == 1);  // after 16 reads
    CHECK((s->cpu().io_read(0x4017) & 0x1C) == 0x1C);
  }

  {  // Open bus, the WRAM port, the PPU's ports and counter latch
    RomBuilder b;
    b.native();
    b.emit({0xAD, 0x00, 0x20});  // LDA $2000: nothing there: the last byte on the bus ($20)
    b.emit({0x85, 0x10});        // STA $10
    b.emit({0xA2, 0x00, 0x30, 0x8E, 0x81, 0x21});  // WMADD $7E:3000
    b.sta(0x2183, 0x00);
    b.sta(0x2180, 0x5A);
    b.sta(0x2180, 0xA5);
    b.sta(0x2121, 0x10);  // CGRAM[16] = $7FFF
    b.sta(0x2122, 0xFF);
    b.sta(0x2122, 0x7F);
    b.loop();
    auto s = boot(b);
    s->run_frame();
    CHECK(s->wram()[0x10] == 0x20);
    CHECK(s->wram()[0x3000] == 0x5A && s->wram()[0x3001] == 0xA5);
    CHECK(s->ppu().cgram()[16] == 0x7FFF);
    // The counter latch reads back where the beam was.
    while (s->cpu().vcounter() != 100) s->cpu().core().step();
    s->read_b(0x37, 0);
    const int v = s->cpu().vcounter(), h = s->cpu().hdot();
    s->read_b(0x3F, 0);  // (resets the flip-flops)
    const int lh = s->read_b(0x3C, 0) | (s->read_b(0x3C, 0) & 1) << 8;
    const int lv = s->read_b(0x3D, 0) | (s->read_b(0x3D, 0) & 1) << 8;
    CHECK(lv == v && lh == h);
  }

  {  // Save states: a run after loading repeats the run after saving
    RomBuilder b;
    b.native();
    b.sta(0x4200, 0x81);  // NMI + auto-joypad
    b.emit({0xE8, 0x86, 0x20, 0x80, 0xFB});  // INX; STX $20; BRA back
    auto s = boot(b);
    for (int i = 0; i < 5; ++i) s->run_frame();
    std::vector<u8> state;
    Archive save(state, Archive::Mode::Save);
    s->serialize(save);
    for (int i = 0; i < 5; ++i) s->run_frame();
    const u64 clock = s->cpu().clock();
    const u16 x = s->cpu().core().regs().x;
    Archive load(state, Archive::Mode::Load);
    s->serialize(load);
    CHECK(load.ok() && load.remaining() == 0);
    for (int i = 0; i < 5; ++i) s->run_frame();
    CHECK(s->cpu().clock() == clock && s->cpu().core().regs().x == x);
  }

  {  // Speed (reported): frames per second running a busy loop
    RomBuilder b;
    b.native();
    b.sta(0x4200, 0x81);
    b.emit({0xE8, 0x86, 0x20, 0x80, 0xFB});
    auto s = boot(b);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 600; ++i) s->run_frame();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("5A22 system: %.0f frames/s (%.0fx a SNES's 60; CPU and timing only)\n", 600 / secs, 600 / secs / 60);
  }

  return test_exit_code("snes_system_test");
}
