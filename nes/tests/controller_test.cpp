// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/tests/test_util.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {

// Eight reads of $4016 or $4017, strobing first. Returns the D0 bits, first read in bit 0.
u8 read_port(Bus& bus, int port, bool do_strobe = true) {
  if (do_strobe) {
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
  }
  u8 result = 0;
  for (int i = 0; i < 8; ++i) result |= static_cast<u8>((bus.read(0x4016 + port) & 1) << i);
  return result;
}

}  // namespace

int main(int, char**) {
  // --- the serial protocol, directly on the bus ---
  {
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0b10100101);
    bus.set_buttons(1, 0b01010010);
    CHECK_EQ(read_port(bus, 0), 0b10100101);  // A,B,Select,Start,Up,Down,Left,Right in order
    CHECK_EQ(read_port(bus, 1), 0b01010010);  // port 2 is independent
  }
  {
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0x01);
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
    for (int i = 0; i < 8; ++i) bus.read(0x4016);
    CHECK_EQ(bus.read(0x4016) & 1, 1);  // after eight reads an official pad returns 1s
    CHECK_EQ(bus.read(0x4016) & 1, 1);
  }
  {
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0b00000010);  // only B held
    bus.write(0x4016, 1);            // strobe stays high: every read reports A
    CHECK_EQ(bus.read(0x4016) & 1, 0);
    CHECK_EQ(bus.read(0x4016) & 1, 0);
    bus.set_buttons(0, 0b00000001);  // now A held: visible immediately while the strobe is high
    CHECK_EQ(bus.read(0x4016) & 1, 1);
    CHECK_EQ(bus.read(0x4016) & 1, 1);
  }
  {
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0xFF);
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
    bus.set_buttons(0, 0x00);  // changes after the latch do not affect the in-progress read-out
    CHECK_EQ(read_port(bus, 0, /*do_strobe=*/false), 0xFF);
    CHECK_EQ(read_port(bus, 0), 0x00);  // a new strobe picks the new state up
  }
  {
    Bus bus;  // reads leave the upper three bits to the CPU's data bus
    bus.power_on();
    bus.set_buttons(0, 0x01);
    bus.write(0x4016, 1);   // the written value 1 is now on the bus ...
    bus.write(0x4016, 0);   // ... and then 0
    CHECK_EQ(bus.read(0x4016), 0x01);  // open bus upper bits (0) | A held
    bus.write(0x0000, 0xE0);           // put $E0 on the bus via a RAM write
    CHECK_EQ(bus.read(0x4016) & 0xE0, 0xE0);
    CHECK_EQ(bus.read(0x4016) & 0x1F, 0x00);  // D1-D4 (expansion port) read 0
  }
  {
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0xFF);
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
    const u8 first = bus.peek(0x4016);  // debugger reads must not consume bits
    (void)first;
    CHECK_EQ(read_port(bus, 0, false), 0xFF);
  }

  // --- the same thing through the emulated CPU, the way a game does it ---
  {
    Nes nes;
    // forever: strobe; read 8 bits into $10 (first bit ends up in bit 0 after eight RORs);
    // $11 gets a copy once a pass is complete, so the test never samples mid-read-out
    const std::vector<u8> code = {
        0xA9, 0x01, 0x8D, 0x16, 0x40,  // $8000 LDA #1 ; STA $4016
        0xA9, 0x00, 0x8D, 0x16, 0x40,  // $8005 LDA #0 ; STA $4016
        0xA2, 0x08,                    // $800A LDX #8
        0xAD, 0x16, 0x40,              // $800C LDA $4016
        0x4A,                          // $800F LSR A      (D0 -> carry)
        0x66, 0x10,                    // $8010 ROR $10
        0xCA,                          // $8012 DEX
        0xD0, 0xF7,                    // $8013 BNE $800C
        0xA5, 0x10, 0x85, 0x11,        // $8015 LDA $10 ; STA $11   (publish the finished byte)
        0x4C, 0x00, 0x80};             // $8019 JMP $8000
    auto rom = test::make_nrom(code);
    std::string err;
    CHECK(nes.load(rom.data(), rom.size(), err));
    nes.set_buttons(0, 0b01100110);
    for (int i = 0; i < 400; ++i) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x11), 0b01100110);
    nes.set_buttons(0, 0b10011001);
    for (int i = 0; i < 400; ++i) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x11), 0b10011001);
    nes.set_buttons(0, 0x00);
    for (int i = 0; i < 400; ++i) nes.cpu().step();
    CHECK_EQ(nes.bus().peek(0x11), 0x00);
  }

  // --- controller state survives a save state ---
  {
    Nes a, b;
    const std::vector<u8> idle = {0x4C, 0x00, 0x80};
    auto rom = test::make_nrom(idle);
    std::string err;
    CHECK(a.load(rom.data(), rom.size(), err));
    CHECK(b.load(rom.data(), rom.size(), err));
    a.set_buttons(0, 0b11001100);
    a.bus().write(0x4016, 1);
    a.bus().write(0x4016, 0);
    a.bus().read(0x4016);  // consume bit 0 (0), so the register is mid-read-out
    a.bus().read(0x4016);  // bit 1 (0)
    std::vector<u8> state;
    a.save_state(state);
    CHECK(b.load_state(state));
    u8 rest_a = 0, rest_b = 0;
    for (int i = 0; i < 6; ++i) {
      rest_a |= static_cast<u8>((a.bus().read(0x4016) & 1) << i);
      rest_b |= static_cast<u8>((b.bus().read(0x4016) & 1) << i);
    }
    CHECK_EQ(rest_a, rest_b);
    CHECK_EQ(rest_a, 0b110011);  // bits 2..7 of 0b11001100
  }
  {
    // Reads on consecutive CPU cycles (DMA halt cycles repeating a $4016 read)
    // clock the shift register once; a gap of one cycle makes them separate.
    Bus bus;
    bus.power_on();
    bus.set_buttons(0, 0b00000101);  // A and Select
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
    auto read_at_next_cycle = [&] {
      bus.tick_begin(false);
      const u8 v = bus.read(0x4016);
      bus.tick_end();
      return static_cast<u8>(v & 1);
    };
    CHECK_EQ(read_at_next_cycle(), 1);  // A
    CHECK_EQ(read_at_next_cycle(), 1);  // the very next cycle: still A (no new clock)
    CHECK_EQ(read_at_next_cycle(), 1);  // and again
    bus.tick_begin(false);              // a cycle without a $4016 read
    bus.tick_end();
    CHECK_EQ(read_at_next_cycle(), 0);  // B
    bus.tick_begin(false);
    bus.tick_end();
    CHECK_EQ(read_at_next_cycle(), 1);  // Select
    // Port 2 keeps its own history: alternating ports never count as repeats.
    bus.set_buttons(1, 0b00000010);
    bus.write(0x4016, 1);
    bus.write(0x4016, 0);
    bus.tick_begin(false);
    CHECK_EQ(bus.read(0x4017) & 1, 0);
    bus.tick_end();
    bus.tick_begin(false);
    CHECK_EQ(bus.read(0x4016) & 1, 1);  // port 1 restarted at A
    bus.tick_end();
    bus.tick_begin(false);
    CHECK_EQ(bus.read(0x4017) & 1, 1);  // port 2's B: its previous read was two cycles ago
    bus.tick_end();
  }
  return test_exit_code("controller_test");
}
