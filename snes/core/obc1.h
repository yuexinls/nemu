// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The OBC-1 (Metal Combat: Falcon's Revenge): a helper for a sprite table
// (OAM-shaped) kept in its 8 KiB of battery RAM, at $00-$3F/$80-$BF:$6000-$7FFF.
//
// The table is at $1C00 or $1800 of the RAM ($1FF5 bit 0 picks $1800). $1FF6
// picks a sprite (0-127): $1FF0-$1FF3 are its four bytes (table + 4n), and
// $1FF4 its two high bits, packed four sprites to a byte after the 512 bytes
// (table + $200 + n/4, at bit 2*(n%4)). Everything else, the registers too,
// is plain RAM; at power-on the chip takes its settings from what the RAM
// holds at $1FF5/$1FF6 (read at its first access, so a battery file copied
// in after power-on counts). Behaviour as bsnes; Nukora's own code.
class Obc1 {
 public:
  explicit Obc1(std::vector<u8>& ram) : ram_(ram) {}

  void power() { s_.settled = false; }

  u8 read(u16 a);  // a: $6000-$7FFF
  void write(u16 a, u8 data);

  void serialize(Archive& ar) { ar.io(s_); }

 private:
  u8 ram_read(u32 a) const { return ram_.empty() ? 0 : ram_[a % ram_.size()]; }
  void ram_write(u32 a, u8 v) {
    if (!ram_.empty()) ram_[a % ram_.size()] = v;
  }
  void settle();
  u32 sprite() const { return s_.base + (u32(s_.address) << 2); }
  u32 high_bits() const { return s_.base + 0x200 + (s_.address >> 2); }

  std::vector<u8>& ram_;
  struct State {
    u16 base = 0x1C00;
    u8 address = 0, shift = 0;
    bool settled = false;  // the settings read from RAM since power-on
    u8 pad = 0;            // (no padding in a save state: see Archive::io)
  } s_;
};

}  // namespace emu::snes
