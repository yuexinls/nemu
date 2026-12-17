// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The SPC7110 (Far East of Eden Zero, Momotarou Dentetsu Happy, Super Power
// League 4), with the Epson RTC-4513 of Far East of Eden Zero.
//
// The ROM is a 1 MiB program ROM (P-ROM: $C0-$CF, and $00-$0F/$80-$8F:8000+)
// then the data ROM (D-ROM), of which $D0-$DF, $E0-$EF, $F0-$FF show the
// 1 MiB pages $4831-$4833 pick ($10-$3F/$90-$BF:8000+ likewise). Battery RAM
// at $00-$3F/$80-$BF:$6000-$7FFF while $4830 bit 7 is set.
//
// - The decompression unit ($4800-$480C; $50:xxxx reads $4800 too): a table
//   in D-ROM gives each entry's mode (1, 2 or 4 bits per pixel) and data
//   address; an adaptive binary arithmetic coder with 53 model states, a
//   move-to-front colour list and pixel-neighbourhood contexts; out comes
//   SNES tile data, a tile (8, 16 or 32 bytes) at a time.
// - The data port ($4810-$481A): reads D-ROM at a pointer, with an offset and
//   a step, stepping as the mode register says.
// - The arithmetic unit ($4820-$482F): 16x16 multiply, 32/16 divide, signed
//   or not; results at once.
// - The RTC-4513 ($4840-$4842): a BCD clock in sixteen nibble registers,
//   counting emulated seconds from the time it is given (the console adapter
//   gives the host's local time at load: the core keeps no host clock).
//
// Following bsnes (byuu's rewrite of the decompressor after neviksti's
// reverse engineering) in behaviour; Nemu's own code. Decompression is
// instant (the status bit is ready at once).
class Spc7110 {
 public:
  Spc7110(const std::vector<u8>& rom, std::vector<u8>& ram, bool rtc) : rom_(rom), ram_(ram), has_rtc_(rtc) {}

  void power();
  void reset();

  // The SNES's side of the cartridge: false where nothing answers (open bus).
  bool read(u32 addr, u8& value);
  bool write(u32 addr, u8 data);

  // The RTC: seconds since 1970 as local time (the adapter's choice), and the
  // emulated time going by (master clocks).
  void set_time(s64 local_seconds);
  void advance(u64 master, bool pal);
  bool has_rtc() const { return has_rtc_; }

  void serialize(Archive& ar);

 private:
  u8 io_read(u16 addr);
  void io_write(u16 addr, u8 data);
  u8 prom_read(u32 offset) const;
  u8 datarom_read(u32 addr) const;
  u8 mcurom_read(u32 addr) const;

  // decompression unit
  void dcu_load_address();
  void dcu_begin();
  u8 dcu_read();
  void dec_init(u32 mode, u32 origin);
  void dec_decode();
  // data port
  u32 data_offset() const { return s_.r4811 | s_.r4812 << 8 | u32(s_.r4813) << 16; }
  u32 data_adjust() const { return s_.r4814 | s_.r4815 << 8; }
  u32 data_stride() const { return s_.r4816 | s_.r4817 << 8; }
  void set_data_offset(u32 a) {
    s_.r4811 = u8(a);
    s_.r4812 = u8(a >> 8);
    s_.r4813 = u8(a >> 16);
  }
  void set_data_adjust(u32 a) {
    s_.r4814 = u8(a);
    s_.r4815 = u8(a >> 8);
  }
  void data_port_read();
  void data_port_increment_4810();
  void data_port_increment(int which);  // 1: $4814, 2: $4815, 3: $481A
  // arithmetic
  void alu_multiply();
  void alu_divide();
  // RTC
  u8 rtc_io_read(u16 addr);
  void rtc_io_write(u16 addr, u8 data);
  u8 rtc_read(u8 index);
  void rtc_write(u8 index, u8 data);
  void rtc_tick_second();

  const std::vector<u8>& rom_;
  std::vector<u8>& ram_;
  bool has_rtc_;

  struct Context {
    u8 prediction, swap;
  };
  struct State {
    // decompression unit
    u8 r4801 = 0, r4802 = 0, r4803 = 0, r4804 = 0, r4805 = 0, r4806 = 0, r4807 = 0;
    u8 r4809 = 0, r480a = 0, r480b = 0, r480c = 0;
    u8 dcu_mode = 0;
    u32 dcu_address = 0;
    u32 dcu_offset = 0;
    u8 dcu_tile[32] = {};
    // the decompressor
    Context context[5][15] = {};
    u32 bpp = 1, offset = 0, bits = 8;
    u16 range = 0, input = 0;
    u8 output = 0;
    u64 pixels = 0, colormap = 0;
    u32 result = 0;
    // data port
    u8 r4810 = 0, r4811 = 0, r4812 = 0, r4813 = 0, r4814 = 0, r4815 = 0, r4816 = 0, r4817 = 0, r4818 = 0;
    // arithmetic
    u8 r4820 = 0, r4821 = 0, r4822 = 0, r4823 = 0, r4824 = 0, r4825 = 0, r4826 = 0, r4827 = 0;
    u8 r4828 = 0, r4829 = 0, r482a = 0, r482b = 0, r482c = 0, r482d = 0, r482e = 0, r482f = 0;
    // memory control
    u8 r4830 = 0, r4831 = 0, r4832 = 1, r4833 = 2, r4834 = 0;
    // RTC-4513
    u8 rtc_select = 0, rtc_state = 0, rtc_mdr = 0, rtc_offset = 0;
    u8 second = 0, minute = 0, hour = 0, day = 1, month = 1, year = 0, weekday = 0;  // binary
    bool meridian = false, atime = true;  // (atime: 24-hour)
    bool hold = false, calendar = true, pause = false, stop = false, test = false;
    bool irqmask = false, irqduty = false, irqflag = false, roundseconds = false;
    u8 irqperiod = 0;
    u8 dayram = 0, monthram = 0, resync = 0;
    u64 rtc_clock = 0;  // master clocks into the current second
    u64 last_master = 0;
  } s_;
};

}  // namespace emu::snes
