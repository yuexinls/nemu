// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/tests/test_util.h"
#include "nes/core/apu.h"

using namespace emu;
using namespace emu::nes;

namespace {
void tick(Apu& a, int n) {
  for (int i = 0; i < n; ++i) a.tick();
}
// Ticks until the frame IRQ flag appears; returns the tick count (or -1).
int ticks_until_irq(Apu& a, int limit) {
  for (int i = 1; i <= limit; ++i) {
    a.tick();
    if (a.frame_irq()) return i;
  }
  return -1;
}
}  // namespace

int main(int, char**) {
  // --- length counters: loading needs the channel enabled ---
  {
    Apu a;
    a.power_on();
    a.write(0x4003, 0x18, 0);  // channel disabled: ignored
    CHECK_EQ(a.peek_status() & 1, 0);
    a.write(0x4015, 0x0F, 0);
    a.write(0x4003, 0x18, 0);  // table[3] = 2
    a.write(0x4007, 0x18, 0);
    a.write(0x400B, 0x18, 0);
    a.write(0x400F, 0x18, 0);
    CHECK_EQ(a.peek_status() & 0x0F, 0x0F);
    a.write(0x4015, 0x05, 0);  // disabling clears the counter at once
    CHECK_EQ(a.peek_status() & 0x0F, 0x05);
    a.write(0x4015, 0x00, 0);
    CHECK_EQ(a.peek_status() & 0x0F, 0);
  }

  // --- half-frame clocks (cycles 14913 and 29829 in 4-step mode) ---
  {
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4003, 0x18, 0);  // length 2
    tick(a, 14912);
    CHECK_EQ(a.peek_status() & 1, 1);
    tick(a, 1);                // 14913: length 2 -> 1
    tick(a, 29828 - 14913);
    CHECK_EQ(a.peek_status() & 1, 1);
    tick(a, 1);                // 29829: length 1 -> 0
    CHECK_EQ(a.peek_status() & 1, 0);
  }
  {  // halt flag freezes the counter
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4000, 0x20, 0);  // halt
    a.write(0x4003, 0x18, 0);
    tick(a, 100000);
    CHECK_EQ(a.peek_status() & 1, 1);
  }
  {  // triangle halts through bit 7 of $4008
    Apu a;
    a.power_on();
    a.write(0x4015, 0x04, 0);
    a.write(0x4008, 0x80, 0);
    a.write(0x400B, 0x18, 0);
    tick(a, 100000);
    CHECK_EQ(a.peek_status() & 4, 4);
  }

  // --- frame IRQ: set on cycle 29828 of the 4-step sequence ---
  {
    Apu a;
    a.power_on();
    CHECK_EQ(ticks_until_irq(a, 40000), 29828);
    CHECK_EQ(a.peek_status() & 0x40, 0x40);
    CHECK_EQ(a.read_status() & 0x40, 0x40);  // reading clears it...
    CHECK(!a.frame_irq());
    tick(a, 1);                              // ...but it is re-set on 29829 and 29830
    CHECK(a.frame_irq());
    tick(a, 1);
    a.read_status();
    tick(a, 1);                              // sequence restarted: stays clear
    CHECK(!a.frame_irq());
  }

  // --- $4017: inhibit, 5-step mode, and the 3-vs-4 cycle write delay ---
  {
    Apu a;
    a.power_on();
    tick(a, 29830);
    CHECK(a.frame_irq());
    a.write(0x4017, 0x40, 0);  // inhibit clears the flag immediately...
    CHECK(!a.frame_irq());
    CHECK_EQ(ticks_until_irq(a, 100000), -1);  // ...and keeps it clear
  }
  {
    Apu a;
    a.power_on();
    a.write(0x4017, 0x80, 0);  // 5-step mode never raises the IRQ
    CHECK_EQ(ticks_until_irq(a, 100000), -1);
  }
  {
    Apu a, b;
    a.power_on();
    b.power_on();
    a.write(0x4017, 0x00, 100);  // even cycle: effective after 3 cycles
    b.write(0x4017, 0x00, 101);  // odd cycle: after 4
    CHECK_EQ(ticks_until_irq(a, 40000), 3 + 29828);
    CHECK_EQ(ticks_until_irq(b, 40000), 4 + 29828);
  }
  {  // 5-step mode clocks a half frame as soon as the write takes effect
    Apu a;
    a.power_on();
    a.write(0x4015, 0x01, 0);
    a.write(0x4003, 0x18, 0);  // length 2
    a.write(0x4017, 0x80, 100);
    tick(a, 3);                // write takes effect: immediate half-frame clock, length 2 -> 1
    tick(a, 14912);
    CHECK_EQ(a.peek_status() & 1, 1);  // one cycle before the next half-frame event
    tick(a, 1);                        // sequence cycle 14913: length 1 -> 0
    CHECK_EQ(a.peek_status() & 1, 0);
  }

  // --- save state round trip ---
  {
    Apu a;
    a.power_on();
    a.write(0x4015, 0x03, 0);
    a.write(0x4003, 0x08, 0);
    tick(a, 12345);
    std::vector<u8> buf;
    {
      Archive ar(buf, Archive::Mode::Save);
      a.serialize(ar);
    }
    Apu b;
    b.power_on();
    Archive ar(buf, Archive::Mode::Load);
    b.serialize(ar);
    CHECK(ar.ok());
    CHECK_EQ(ar.remaining(), 0);
    CHECK_EQ(ticks_until_irq(a, 40000), ticks_until_irq(b, 40000));
  }
  return test_exit_code("apu_test");
}
