// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Small hand-assembled LoROM programs for the SNES tests.
#include <initializer_list>
#include <vector>

#include "common/types.h"

namespace emu::snes::testing {

// A 128 KiB LoROM image: code at $00:8000, vectors pointing into it.
struct RomBuilder {
  std::vector<u8> rom = std::vector<u8>(0x20000, 0x00);
  u32 at = 0;  // ROM offset of the next byte
  explicit RomBuilder(bool fast = false, u8 country = 0x01) {
    const char title[] = "NUKORA SYSTEM TEST   ";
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
    code({0x40});  // NMI: RTI
    org(0x9100);
    code({0xAD, 0x11, 0x42, 0x40});  // IRQ: LDA $4211 (acknowledge); RTI
    org(0x8000);
  }
  void vector(u32 offset, u16 target) {
    rom[offset] = u8(target);
    rom[offset + 1] = u8(target >> 8);
  }
  void org(u16 addr) { at = addr - 0x8000u; }
  void code(std::initializer_list<u8> bytes) {
    for (u8 b : bytes) rom[at++] = b;
  }
  // Native mode, 8-bit A, 16-bit X/Y: CLC; XCE; REP #$10; SEP #$20
  void native() { code({0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20}); }
  void sta(u16 addr, u8 value) { code({0xA9, value, 0x8D, u8(addr), u8(addr >> 8)}); }  // LDA #v; STA a
  void loop() { code({0x80, 0xFE}); }  // BRA *
};

}  // namespace emu::snes::testing
