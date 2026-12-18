// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The Epson RTC-4513 real-time clock (Far East of Eden Zero's SPC7110
// cartridge; $4840-$4842).
//
// Sixteen 4-bit registers: seconds, minutes, hours, day, month, year (low and
// high BCD digits, with spare and flag bits beside them), weekday, then the
// control registers D (hold, calendar, IRQ flag, round seconds), E (IRQ mask,
// duty, period) and F (pause, stop, 24-hour, test). The digits are kept
// exactly as written, as on the chip: a game may write any pattern and read
// it back. They count in BCD as the chip does (bsnes' rules, which also
// cover the 12-hour clock's 12 -> 1 and its AM/PM flip at 11 -> 12).
//
// Access: $4840 chip select (1 = selected; anything else ends the transfer),
// $4841 the data: a command ($C = read, 3 = write), a start register, then
// registers in turn; $4842 bit 7: ready (always, here).
//
// Time: one second per 21477272 (PAL: 21281370) master clocks of emulated
// time. The core never reads the host's clock: it is given a time at load.
// The clock is battery-backed: file() is its state for the frontend's .rtc,
// with the time (host seconds) it was written, so the clock goes on counting
// while Nukora is closed. Nukora's own code, behaviour after bsnes.
class EpsonRtc {
 public:
  static constexpr size_t kFileSize = 64;

  void power();  // (the transfer state; the time is battery-backed)

  u8 io_read(u16 addr);
  void io_write(u16 addr, u8 data);

  // A new clock: set to `local_seconds` (since 1970), 24-hour, calendar on.
  void set_time(s64 local_seconds);
  void advance(u64 master, bool pal);

  u8* file() { return file_; }

  void serialize(Archive& ar);

  // (for tests) a register's value, without a read's side effects
  u8 peek(int reg) const;

 private:
  u8 read_reg(int reg);
  void write_reg(int reg, u8 data);
  void tick_second();
  void tick_minute();
  void tick_hour();
  void tick_day();
  void tick_month();
  void tick_year();
  s64 host_seconds() const { return s_.host_base + s64(s_.elapsed); }
  void encode_file();
  void apply_file_if_changed();

  struct State {
    // transfer
    u8 select = 0, state = 0, mdr = 0, offset = 0;
    // registers (digits as written)
    u8 secondlo = 0, secondhi = 0, batteryfailure = 0;
    u8 minutelo = 0, minutehi = 0, resync = 0;
    u8 hourlo = 0, hourhi = 0, meridian = 0;
    u8 daylo = 1, dayhi = 0, dayram = 0;
    u8 monthlo = 1, monthhi = 0, monthram = 0;
    u8 yearlo = 0, yearhi = 0;
    u8 weekday = 0;
    u8 hold = 0, calendar = 1, irqflag = 0, roundseconds = 0;
    u8 irqmask = 0, irqduty = 0, irqperiod = 0;
    u8 pause = 0, stop = 0, atime = 1, test = 0;
    u8 holdtick = 0;  // a second went by while held: counted on release
    u8 pad[6] = {};   // (no padding in a save state: see Archive::io)
    // time
    u64 clock = 0;  // master clocks into the current second
    u64 last_master = 0;
    s64 host_base = 0;  // the time given at load
    u64 elapsed = 0;    // emulated seconds since
  } s_;
  u8 file_[kFileSize] = {};
  u8 shadow_[kFileSize] = {};  // the file as last encoded or applied
};

}  // namespace emu::snes
