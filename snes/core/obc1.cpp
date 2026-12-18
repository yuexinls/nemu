// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/obc1.h"

namespace emu::snes {

void Obc1::settle() {
  if (s_.settled) return;
  s_.settled = true;
  s_.base = (ram_read(0x1FF5) & 1) ? 0x1800 : 0x1C00;
  s_.address = ram_read(0x1FF6) & 0x7F;
  s_.shift = u8((ram_read(0x1FF6) & 3) << 1);
}

u8 Obc1::read(u16 a) {
  settle();
  a &= 0x1FFF;
  switch (a) {
    case 0x1FF0:
    case 0x1FF1:
    case 0x1FF2:
    case 0x1FF3: return ram_read(sprite() + (a & 3));
    case 0x1FF4: return ram_read(high_bits());
    default: return ram_read(a);
  }
}

void Obc1::write(u16 a, u8 data) {
  settle();
  a &= 0x1FFF;
  switch (a) {
    case 0x1FF0:
    case 0x1FF1:
    case 0x1FF2:
    case 0x1FF3: ram_write(sprite() + (a & 3), data); return;
    case 0x1FF4: {  // the sprite's two high bits, the other sprites' kept
      const u8 v = ram_read(high_bits());
      ram_write(high_bits(), u8((v & ~(3 << s_.shift)) | (data & 3) << s_.shift));
      return;
    }
    case 0x1FF5:
      s_.base = (data & 1) ? 0x1800 : 0x1C00;
      break;
    case 0x1FF6:
      s_.address = data & 0x7F;
      s_.shift = u8((data & 3) << 1);
      break;
    default: break;
  }
  ram_write(a, data);
}

}  // namespace emu::snes
