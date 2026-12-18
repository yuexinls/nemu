// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// What SingleStepTests does not cover (one instruction from a set state):
// reset, NMI and IRQ (when they are taken, what they push, which vector),
// WAI and STP, save states, and the core's speed.
#include <chrono>
#include <cstdio>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/w65816.h"

using namespace emu;
using emu::snes::W65816;

namespace {

class FlatBus final : public W65816::Bus {
 public:
  FlatBus() : mem(1u << 24, 0) {}
  u8 read(u32 addr, W65816::Cycle) override {
    ++cycles;
    return mem[addr];
  }
  void write(u32 addr, u8 value) override {
    ++cycles;
    mem[addr] = value;
  }
  void idle() override { ++cycles; }
  void load(u32 addr, std::initializer_list<u8> bytes) {
    for (u8 b : bytes) mem[addr++] = b;
  }
  void vector(u16 addr, u16 target) {
    mem[addr] = u8(target);
    mem[addr + 1] = u8(target >> 8);
  }
  std::vector<u8> mem;
  long long cycles = 0;
};

constexpr u8 NOP = 0xEA, CLI = 0x58, SEI = 0x78, CLC = 0x18, XCE = 0xFB, WAI = 0xCB, STP = 0xDB,
             RTI = 0x40, INX = 0xE8;

}  // namespace

int main() {
  {  // Reset: emulation mode, I set, the reset vector; registers as the datasheet says
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    W65816 cpu(bus);
    cpu.regs().e = false;
    cpu.regs().p = 0x08;  // (D set: reset clears it)
    cpu.regs().d = 0x1234;
    cpu.regs().dbr = 0x7E;
    cpu.regs().x = 0x1234;
    cpu.reset();
    const auto& r = cpu.regs();
    CHECK(r.e && r.pc == 0x8000 && r.pbr == 0 && r.dbr == 0 && r.d == 0);
    CHECK((r.p & 0x34) == 0x34 && !(r.p & 0x08));  // M, X, I set; D clear
    CHECK((r.s >> 8) == 1 && r.x == 0x34);         // stack in page 1, 8-bit index
    CHECK_EQ(bus.cycles, 7);
  }

  {  // IRQ in emulation mode: taken one instruction after CLI; pushes PC and P with B = 0
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    bus.vector(0xFFFE, 0x9000);
    bus.load(0x8000, {CLI, NOP, NOP, NOP});
    bus.load(0x9000, {NOP});
    W65816 cpu(bus);
    cpu.reset();
    cpu.set_irq(true);
    cpu.step();  // CLI: the line is sampled before I clears...
    CHECK(cpu.regs().pc == 0x8001);
    cpu.step();  // ...so the next instruction still runs
    CHECK(cpu.regs().pc == 0x8002);
    const u16 s = cpu.regs().s;
    const long long before = bus.cycles;
    cpu.step();  // the interrupt
    CHECK(cpu.regs().pc == 0x9000 && cpu.regs().pbr == 0);
    CHECK_EQ(bus.cycles - before, 7);
    CHECK(bus.mem[s] == 0x80 && bus.mem[u16(s - 1)] == 0x02);  // the return address
    CHECK((bus.mem[u16(s - 2)] & 0x10) == 0);                  // B clear: an IRQ, not BRK
    CHECK(cpu.regs().p & 0x04);                                // I set
    cpu.step();  // the handler runs (I is set now: no second interrupt)
    CHECK(cpu.regs().pc == 0x9001);
  }

  {  // IRQ with I set: ignored
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    bus.vector(0xFFFE, 0x9000);
    bus.load(0x8000, {NOP, NOP, NOP});
    W65816 cpu(bus);
    cpu.reset();
    cpu.set_irq(true);
    for (int i = 0; i < 3; ++i) cpu.step();
    CHECK(cpu.regs().pc == 0x8003);
  }

  {  // NMI in native mode: edge-latched, ignores I, pushes the program bank; RTI returns to it
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    bus.vector(0xFFEA, 0x9000);
    bus.load(0x8000, {CLC, XCE, 0x5C, 0x00, 0x00, 0x12});  // native; JML $12:0000
    bus.load(0x120000, {NOP, NOP, NOP});
    bus.load(0x9000, {RTI});
    W65816 cpu(bus);
    cpu.reset();
    cpu.step();
    cpu.step();
    cpu.step();
    CHECK(!cpu.regs().e && cpu.regs().pbr == 0x12 && cpu.regs().pc == 0x0000);
    cpu.regs().p |= 0x08;  // D: interrupts clear it
    cpu.nmi();
    cpu.step();  // NOP (the NMI is noticed during it)
    const long long before = bus.cycles;
    cpu.step();  // the NMI
    CHECK(cpu.regs().pc == 0x9000 && cpu.regs().pbr == 0);
    CHECK_EQ(bus.cycles - before, 8);  // (native mode: one more push, the bank)
    CHECK(!(cpu.regs().p & 0x08));
    cpu.step();  // RTI
    CHECK(cpu.regs().pbr == 0x12 && cpu.regs().pc == 0x0001 && (cpu.regs().p & 0x08));
    cpu.step();
    CHECK(cpu.regs().pc == 0x0002);  // (taken once: an edge)
  }

  {  // WAI: waits; an IRQ ends it even with I set (then no interrupt is taken)
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    bus.vector(0xFFFE, 0x9000);
    bus.load(0x8000, {WAI, INX, CLI, WAI, NOP});
    W65816 cpu(bus);
    cpu.reset();
    cpu.step();
    CHECK(cpu.waiting());
    for (int i = 0; i < 5; ++i) cpu.step();
    CHECK(cpu.waiting() && cpu.regs().pc == 0x8001);
    cpu.set_irq(true);
    cpu.step();  // wakes, then INX
    CHECK(!cpu.waiting() && cpu.regs().pc == 0x8002 && cpu.regs().x == 1);
    cpu.set_irq(false);
    cpu.step();  // CLI
    cpu.step();  // WAI
    CHECK(cpu.waiting());
    cpu.set_irq(true);
    cpu.step();  // wakes into the interrupt
    CHECK(cpu.regs().pc == 0x9000);
  }

  {  // STP: stopped until reset
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    bus.load(0x8000, {STP, NOP});
    W65816 cpu(bus);
    cpu.reset();
    cpu.step();
    cpu.set_irq(true);
    cpu.nmi();
    for (int i = 0; i < 4; ++i) cpu.step();
    CHECK(cpu.stopped() && cpu.regs().pc == 0x8001);
    cpu.reset();
    CHECK(!cpu.stopped() && cpu.regs().pc == 0x8000);
  }

  {  // Save states: the same run after a load
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    // A loop: INX; BNE back; then the native-mode switch so the state has e=0
    bus.load(0x8000, {CLC, XCE, 0xC2, 0x30, INX, 0xD0, 0xFD, SEI, 0x80, 0xFA});
    W65816 cpu(bus);
    cpu.reset();
    for (int i = 0; i < 100; ++i) cpu.step();
    std::vector<u8> state;
    Archive save(state, Archive::Mode::Save);
    cpu.serialize(save);
    for (int i = 0; i < 1000; ++i) cpu.step();
    const W65816::Registers after = cpu.regs();
    Archive load(state, Archive::Mode::Load);
    cpu.serialize(load);
    CHECK(load.ok() && load.remaining() == 0);
    for (int i = 0; i < 1000; ++i) cpu.step();
    CHECK(cpu.regs().pc == after.pc && cpu.regs().x == after.x && cpu.regs().p == after.p && cpu.regs().e == after.e);
  }

  {  // Speed (reported, not checked): the SNES needs about 2.7 million cycles a second
    FlatBus bus;
    bus.vector(0xFFFC, 0x8000);
    // A mix: LDA $10,X; ADC #$1234; STA $7E2000,X; INX; INX; BNE; (native, 16-bit)
    bus.load(0x8000, {CLC, XCE, 0xC2, 0x30, 0xB5, 0x10, 0x69, 0x34, 0x12, 0x9F, 0x00, 0x20, 0x7E, INX, INX, 0xD0,
                      0xF3, 0x80, 0xF1});
    W65816 cpu(bus);
    cpu.reset();
    const auto start = std::chrono::steady_clock::now();
    while (bus.cycles < 50'000'000) cpu.step();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("65816: %.0f million cycles/s (%.0f times a SNES CPU's ~2.7)\n", bus.cycles / secs / 1e6,
                bus.cycles / secs / 2.68e6);
  }

  return test_exit_code("w65816_unit_test");
}
