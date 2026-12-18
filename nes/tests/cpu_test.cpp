// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Behaviors nestest cannot see: interrupts, BRK, and state save/load.
#include "common/tests/test_util.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {

// Handlers: NMI at $8100 and IRQ at $8200 each do `INC $10 / $11; RTI`.
const std::vector<std::pair<u16, std::vector<u8>>> kHandlers = {
    {0x8100, {0xE6, 0x10, 0x40}},  // INC $10 ; RTI
    {0x8200, {0xE6, 0x11, 0x40}},  // INC $11 ; RTI
};

bool boot(Nes& nes, const std::vector<u8>& code) {
  auto rom = test::make_nrom(code, 0x8100, 0x8000, 0x8200, kHandlers);
  std::string err;
  return nes.load(rom.data(), rom.size(), err);
}

}  // namespace

int main(int, char**) {
  // --- power-on state and cycle counting ---
  {
    Nes nes;
    CHECK(boot(nes, {0xA9, 0x42,        // LDA #$42      2
                     0x8D, 0x00, 0x02,  // STA $0200     4
                     0xA2, 0x05,        // LDX #$05      2
                     0xE8}));           // INX           2
    CHECK_EQ(nes.cpu().regs().pc, 0x8000);
    CHECK_EQ(nes.cpu().regs().sp, 0xFD);
    CHECK_EQ(nes.cpu().regs().p, 0x24);
    CHECK_EQ(nes.bus().cycles(), 7);
    nes.cpu().step();
    CHECK_EQ(nes.bus().cycles(), 9);
    nes.cpu().step();
    CHECK_EQ(nes.bus().cycles(), 13);
    CHECK_EQ(nes.bus().peek(0x0200), 0x42);
    nes.cpu().step();
    nes.cpu().step();
    CHECK_EQ(nes.cpu().regs().x, 6);
    CHECK_EQ(nes.bus().cycles(), 17);
  }

  // --- NMI: edge-triggered, B clear on the stack, returns via RTI ---
  {
    Nes nes;
    CHECK(boot(nes, {0x4C, 0x00, 0x80}));  // JMP $8000
    nes.cpu().step();
    nes.bus().set_nmi_line(true);
    nes.cpu().step();  // the JMP during which the edge arrives
    const u64 before = nes.bus().cycles();
    nes.cpu().step();  // interrupt sequence
    CHECK_EQ(nes.bus().cycles() - before, 7);
    CHECK_EQ(nes.cpu().regs().pc, 0x8100);
    CHECK_EQ(nes.cpu().regs().sp, 0xFD - 3);
    CHECK_EQ(nes.bus().peek(0x01FD), 0x80);  // return address $8000, high
    CHECK_EQ(nes.bus().peek(0x01FC), 0x00);  //                       low
    CHECK_EQ(nes.bus().peek(0x01FB) & 0x30, 0x20);  // U set, B clear
    CHECK(nes.cpu().regs().p & Cpu::FlagI);
    nes.cpu().step();  // INC $10
    nes.cpu().step();  // RTI
    CHECK_EQ(nes.cpu().regs().pc, 0x8000);
    CHECK_EQ(nes.bus().peek(0x10), 1);
    for (int i = 0; i < 5; ++i) nes.cpu().step();  // line still high: no second NMI
    CHECK_EQ(nes.bus().peek(0x10), 1);
    nes.bus().set_nmi_line(false);
    nes.cpu().step();
    nes.bus().set_nmi_line(true);  // new edge -> second NMI
    for (int i = 0; i < 6; ++i) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x10), 2);
  }

  // --- IRQ: level-triggered, masked by I, and CLI delays it by one instruction ---
  {
    Nes nes;
    CHECK(boot(nes, {0x58,    // $8000 CLI
                     0xEA,    // $8001 NOP
                     0xEA,    // $8002 NOP
                     0x4C, 0x03, 0x80}));
    nes.bus().set_irq_line(Bus::IrqTest, true);
    nes.cpu().step();  // CLI: IRQ still masked when it was polled
    CHECK_EQ(nes.cpu().regs().pc, 0x8001);
    nes.cpu().step();  // NOP runs before the IRQ is taken
    CHECK_EQ(nes.cpu().regs().pc, 0x8002);
    nes.cpu().step();  // IRQ sequence
    CHECK_EQ(nes.cpu().regs().pc, 0x8200);
    CHECK_EQ(nes.bus().peek(0x01FD), 0x80);
    CHECK_EQ(nes.bus().peek(0x01FC), 0x02);
    CHECK_EQ(nes.bus().peek(0x01FB) & 0x30, 0x20);  // B clear
    nes.bus().set_irq_line(Bus::IrqTest, false);
    nes.cpu().step();  // INC $11
    nes.cpu().step();  // RTI
    CHECK_EQ(nes.cpu().regs().pc, 0x8002);
    CHECK_EQ(nes.bus().peek(0x11), 1);
    CHECK(!(nes.cpu().regs().p & Cpu::FlagI));
  }

  // --- IRQ stays masked while I is set ---
  {
    Nes nes;
    CHECK(boot(nes, {0x4C, 0x00, 0x80}));
    nes.bus().set_irq_line(Bus::IrqMapper, true);
    for (int i = 0; i < 10; ++i) nes.cpu().step();
    CHECK_EQ(nes.cpu().regs().pc, 0x8000);
    CHECK_EQ(nes.bus().peek(0x11), 0);
  }

  // --- BRK: pushes PC+2 with B set, uses the IRQ vector ---
  {
    Nes nes;
    CHECK(boot(nes, {0x00, 0xFF}));  // BRK + padding byte
    const u64 before = nes.bus().cycles();
    nes.cpu().step();
    CHECK_EQ(nes.bus().cycles() - before, 7);
    CHECK_EQ(nes.cpu().regs().pc, 0x8200);
    CHECK_EQ(nes.bus().peek(0x01FD), 0x80);
    CHECK_EQ(nes.bus().peek(0x01FC), 0x02);
    CHECK_EQ(nes.bus().peek(0x01FB) & 0x30, 0x30);  // B and U set
  }

  // --- an NMI arriving during BRK hijacks the vector (BRK's B flag is kept) ---
  {
    Nes nes;
    CHECK(boot(nes, {0x00, 0xFF}));
    nes.bus().set_nmi_line(true);
    nes.cpu().step();
    CHECK_EQ(nes.cpu().regs().pc, 0x8100);
    CHECK_EQ(nes.bus().peek(0x01FB) & 0x30, 0x30);
  }

  // --- KIL jams the CPU but time keeps passing ---
  {
    Nes nes;
    CHECK(boot(nes, {0x02}));
    nes.cpu().step();
    CHECK(nes.cpu().jammed());
    const u64 c = nes.bus().cycles();
    nes.cpu().step();
    CHECK(nes.bus().cycles() > c);
  }

  // --- OAM DMA: 513 cycles from an even write cycle, 514 from an odd one ---
  for (int variant = 0; variant < 2; ++variant) {
    Nes nes;
    std::vector<u8> code;
    if (variant == 1) code = {0xA5, 0x00};                    // LDA $00 (3 cycles) flips the parity
    code.insert(code.end(), {0xA9, 0x02});                    // LDA #$02
    code.insert(code.end(), {0x8D, 0x14, 0x40});              // STA $4014
    const u16 loop = static_cast<u16>(0x8000 + code.size());
    code.insert(code.end(), {0x4C, static_cast<u8>(loop & 0xFF), static_cast<u8>(loop >> 8)});  // JMP loop
    CHECK(boot(nes, code));
    for (unsigned i = 0; i < 256; ++i) nes.bus().write(static_cast<u16>(0x0200 + i), static_cast<u8>(i ^ 0x5A));
    for (int i = 0; i < (variant == 1 ? 2 : 1); ++i) nes.cpu().step();  // LDA(s)
    nes.cpu().step();  // STA: only requests the DMA
    const u64 c = nes.bus().cycles();
    CHECK(nes.bus().dma_pending());
    CHECK_EQ(c & 1, variant == 0 ? 1 : 0);  // the two variants really do differ in parity
    nes.cpu().step();  // DMA, then JMP (3 cycles)
    CHECK(!nes.bus().dma_pending());
    CHECK_EQ(nes.bus().cycles() - c - 3, (c & 1) ? 513 : 514);
    bool same = true;
    for (unsigned i = 0; i < 256; ++i) same &= nes.bus().ppu().oam()[i] == static_cast<u8>(i ^ 0x5A);
    CHECK(same);
  }

  // --- vblank NMI end to end: PPU -> bus -> CPU, once per frame ---
  {
    Nes nes;
    CHECK(boot(nes, {0xA9, 0x80,        // LDA #$80
                     0x8D, 0x00, 0x20,  // STA $2000   (NMI enable)
                     0x4C, 0x05, 0x80}));  // JMP $8005
    while (nes.bus().cycles() < 27000) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x10), 0);  // vblank begins at cycle ~27394
    while (nes.bus().cycles() < 28000) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x10), 1);
    while (nes.bus().cycles() < 57000) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x10), 1);
    while (nes.bus().cycles() < 58000) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x10), 2);
  }

  // --- run_frame advances exactly one PPU frame ---
  {
    Nes nes;
    CHECK(boot(nes, {0x4C, 0x00, 0x80}));
    const u64 f0 = nes.bus().ppu().frame();
    nes.run_frame();
    CHECK_EQ(nes.bus().ppu().frame(), f0 + 1);
  }

  // --- save states: round trip, determinism, and rejection of bad input ---
  {
    Nes a, b;
    CHECK(boot(a, {0xE6, 0x20, 0x4C, 0x00, 0x80}));  // INC $20 ; JMP $8000
    CHECK(boot(b, {0xE6, 0x20, 0x4C, 0x00, 0x80}));
    for (int i = 0; i < 100; ++i) a.cpu().step();
    std::vector<u8> state;
    a.save_state(state);
    for (int i = 0; i < 200; ++i) a.cpu().step();
    CHECK(b.load_state(state));
    for (int i = 0; i < 200; ++i) b.cpu().step();
    CHECK_EQ(a.bus().cycles(), b.bus().cycles());  // same continuation after restore
    CHECK_EQ(a.cpu().regs().pc, b.cpu().regs().pc);
    CHECK_EQ(a.bus().peek(0x20), b.bus().peek(0x20));

    std::vector<u8> bad = state;
    bad.pop_back();
    const u64 cyc = b.bus().cycles();
    CHECK(!b.load_state(bad));
    CHECK_EQ(b.bus().cycles(), cyc);  // failed load left the machine untouched
    bad = state;
    bad[0] ^= 0xFF;
    CHECK(!b.load_state(bad));

    Nes other;  // a state from one game must not load into another
    CHECK(boot(other, {0xEA, 0xEA, 0x4C, 0x00, 0x80}));
    CHECK(!other.load_state(state));
  }
  return test_exit_code("cpu_test");
}
