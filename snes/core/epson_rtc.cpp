// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/epson_rtc.h"

namespace emu::snes {

namespace {
enum : u8 { kMode, kSeek, kRead, kWrite };

void civil_from_days(s64 days, s64& y, s64& m, s64& d) {  // (Howard Hinnant's algorithm)
  const s64 z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
  const s64 doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const s64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = yoe + era * 400 + (m <= 2);
}
}  // namespace

void EpsonRtc::power() {
  s_.select = 0;
  s_.state = kMode;
  s_.mdr = 0;
  s_.offset = 0;
  s_.last_master = 0;
}

void EpsonRtc::set_time(s64 t) {
  s_.host_base = t;
  s_.elapsed = 0;
  s_.clock = 0;
  s64 days = t / 86400, secs = t % 86400;
  if (secs < 0) {
    secs += 86400;
    --days;
  }
  s64 y, m, d;
  civil_from_days(days, y, m, d);
  const int sec = int(secs % 60), min = int(secs / 60 % 60), hour = int(secs / 3600), year = int(((y % 100) + 100) % 100);
  s_.secondlo = u8(sec % 10);
  s_.secondhi = u8(sec / 10);
  s_.minutelo = u8(min % 10);
  s_.minutehi = u8(min / 10);
  s_.hourlo = u8(hour % 10);
  s_.hourhi = u8(hour / 10);
  s_.daylo = u8(d % 10);
  s_.dayhi = u8(d / 10);
  s_.monthlo = u8(m % 10);
  s_.monthhi = u8(m / 10);
  s_.yearlo = u8(year % 10);
  s_.yearhi = u8(year / 10);
  s_.weekday = u8(((days % 7) + 11) % 7);  // (1970-01-01: Thursday)
  s_.batteryfailure = 0;
  s_.meridian = 0;
  s_.atime = 1;
  s_.calendar = 1;
  s_.hold = s_.pause = s_.stop = s_.test = 0;
  s_.holdtick = 0;
  encode_file();
}

void EpsonRtc::advance(u64 master, bool pal) {
  apply_file_if_changed();
  const u64 rate = pal ? 21281370 : 21477272;
  if (master < s_.last_master) s_.last_master = master;
  s_.clock += master - s_.last_master;
  s_.last_master = master;
  while (s_.clock >= rate) {
    s_.clock -= rate;
    ++s_.elapsed;
    if (s_.pause || s_.stop) {
      encode_file();  // (stopped: the clock falls behind the host's)
      continue;
    }
    if (s_.hold) s_.holdtick = 1;
    else tick_second();
  }
}

// --- counting (bsnes' rules: digits count on as the chip's do) ---------------

void EpsonRtc::tick_second() {
  if (s_.secondlo <= 8 || s_.secondlo == 12) {
    ++s_.secondlo;
    return;
  }
  s_.secondlo = 0;
  if (s_.secondhi <= 4) {
    ++s_.secondhi;
    return;
  }
  s_.secondhi = 0;
  tick_minute();
}

void EpsonRtc::tick_minute() {
  if (s_.minutelo <= 8 || s_.minutelo == 12) {
    ++s_.minutelo;
    return;
  }
  s_.minutelo = 0;
  if (s_.minutehi <= 4) {
    ++s_.minutehi;
    return;
  }
  s_.minutehi = 0;
  tick_hour();
}

void EpsonRtc::tick_hour() {
  u8& lo = s_.hourlo;
  u8& hi = s_.hourhi;
  if (s_.atime) {  // 24-hour: 00-23
    if (hi < 2) {
      if (lo <= 8 || lo == 12) ++lo;
      else {
        lo = !(lo & 1);
        ++hi;
      }
    } else {
      if (lo != 3 && !(lo & 4)) {
        if (lo <= 8 || lo >= 12) ++lo;
        else {
          lo = !(lo & 1);
          ++hi;
        }
      } else {
        lo = !(lo & 1);
        hi = 0;
        tick_day();
      }
    }
    hi &= 3;
    return;
  }
  // 12-hour: 12, 1 ... 11, with AM/PM flipping at 11 -> 12
  if (hi == 0) {
    if (lo <= 8 || lo == 12) ++lo;
    else {
      lo = !(lo & 1);
      hi ^= 1;
    }
  } else {
    if (lo & 1) s_.meridian ^= 1;
    if (lo < 2 || lo == 4 || lo == 5 || lo == 8 || lo == 12) ++lo;
    else {
      lo = !(lo & 1);
      hi ^= 1;
    }
    if (s_.meridian == 0 && !(lo & 1)) tick_day();
  }
}

void EpsonRtc::tick_day() {
  if (!s_.calendar) return;
  s_.weekday = u8((s_.weekday + 1 + (s_.weekday == 6)) & 7);
  // Months 0x01-0x09, 0x10-0x12 (BCD), indexed as written.
  static constexpr u8 kDays[32] = {30, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31, 30, 31, 30,
                                   31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30};
  u32 days = kDays[(s_.monthhi << 4 | s_.monthlo) & 31];
  if (days == 28) {  // leap years: divisible by 4, in BCD
    if ((s_.yearhi & 1) == 0 && ((s_.yearlo - 0) & 3) == 0) ++days;
    if ((s_.yearhi & 1) == 1 && ((s_.yearlo - 2) & 3) == 0) ++days;
  }
  const u32 day = u32(s_.dayhi) * 10 + s_.daylo;
  if (day >= days) {
    s_.daylo = 1;
    s_.dayhi = 0;
    tick_month();
    return;
  }
  if (s_.daylo <= 8 || s_.daylo == 12) ++s_.daylo;
  else {
    s_.daylo = !(s_.daylo & 1);
    s_.dayhi = (s_.dayhi + 1) & 3;
  }
}

void EpsonRtc::tick_month() {
  if (s_.monthhi == 1 && s_.monthlo >= 2) {  // December
    s_.monthlo = 1;
    s_.monthhi = 0;
    tick_year();
    return;
  }
  if (s_.monthlo <= 8 || s_.monthlo == 12) ++s_.monthlo;
  else {
    s_.monthlo = 0;
    s_.monthhi ^= 1;
  }
}

void EpsonRtc::tick_year() {
  if (s_.yearlo <= 8 || s_.yearlo == 12) {
    ++s_.yearlo;
    return;
  }
  s_.yearlo = 0;
  if (s_.yearhi <= 8 || s_.yearhi == 12) ++s_.yearhi;
  else s_.yearhi = 0;
}

// --- access ------------------------------------------------------------------

u8 EpsonRtc::io_read(u16 addr) {
  apply_file_if_changed();
  switch (addr & 3) {
    case 0: return s_.select;
    case 1:
      if (s_.select != 1) return 0;
      if (s_.state == kWrite) return s_.mdr;
      if (s_.state != kRead) return 0;
      return read_reg(s_.offset++ & 15);
    case 2: return 0x80;  // ready
    default: return 0;
  }
}

void EpsonRtc::io_write(u16 addr, u8 data) {
  apply_file_if_changed();
  data &= 15;
  switch (addr & 3) {
    case 0:
      s_.select = data;
      if (data != 1) {  // (the transfer ends)
        s_.state = kMode;
        s_.offset = 0;
      }
      break;
    case 1:
      if (s_.select != 1) return;
      if (s_.state == kMode) {
        if (data != 0x03 && data != 0x0C) return;
        s_.state = kSeek;
        s_.mdr = data;
      } else if (s_.state == kSeek) {
        s_.state = s_.mdr == 0x0C ? kRead : kWrite;  // ($C reads, 3 writes)
        s_.offset = data;
        s_.mdr = data;
      } else if (s_.state == kWrite) {
        write_reg(s_.offset++ & 15, data);
        s_.mdr = data;
        encode_file();
      }
      break;
    default: break;
  }
}

u8 EpsonRtc::peek(int reg) const {
  switch (reg & 15) {
    case 0: return s_.secondlo;
    case 1: return u8(s_.secondhi | s_.batteryfailure << 3);
    case 2: return s_.minutelo;
    case 3: return u8(s_.minutehi | s_.resync << 3);
    case 4: return s_.hourlo;
    case 5: return u8(s_.hourhi | s_.meridian << 2 | s_.resync << 3);
    case 6: return s_.daylo;
    case 7: return u8(s_.dayhi | s_.dayram << 2 | s_.resync << 3);
    case 8: return s_.monthlo;
    case 9: return u8(s_.monthhi | s_.monthram << 1 | s_.resync << 3);
    case 10: return s_.yearlo;
    case 11: return s_.yearhi;
    case 12: return u8(s_.weekday | s_.resync << 3);
    case 13: return u8(s_.hold | s_.calendar << 1 | (s_.irqflag & !s_.irqmask) << 2 | s_.roundseconds << 3);
    case 14: return u8(s_.irqmask | s_.irqduty << 1 | s_.irqperiod << 2);
    default: return u8(s_.pause | s_.stop << 1 | s_.atime << 2 | s_.test << 3);
  }
}

u8 EpsonRtc::read_reg(int reg) {
  const u8 v = peek(reg);
  if (reg == 13) s_.irqflag = 0;  // (reading register D clears the IRQ flag)
  return v;
}

void EpsonRtc::write_reg(int reg, u8 d) {
  switch (reg) {
    case 0: s_.secondlo = d; break;
    case 1:
      s_.secondhi = d & 7;
      s_.batteryfailure = (d >> 3) & 1;
      break;
    case 2: s_.minutelo = d; break;
    case 3: s_.minutehi = d & 7; break;
    case 4: s_.hourlo = d; break;
    case 5:
      s_.hourhi = d & 3;
      s_.meridian = (d >> 2) & 1;
      if (s_.atime) s_.meridian = 0;
      else s_.hourhi &= 1;
      break;
    case 6: s_.daylo = d; break;
    case 7:
      s_.dayhi = d & 3;
      s_.dayram = (d >> 2) & 1;
      break;
    case 8: s_.monthlo = d; break;
    case 9:
      s_.monthhi = d & 1;
      s_.monthram = (d >> 1) & 3;
      break;
    case 10: s_.yearlo = d; break;
    case 11: s_.yearhi = d; break;
    case 12: s_.weekday = d & 7; break;
    case 13: {
      const bool held = s_.hold;
      s_.hold = d & 1;
      s_.calendar = (d >> 1) & 1;
      s_.roundseconds = (d >> 3) & 1;  // (the IRQ flag cannot be set by a write)
      if (held && !s_.hold && s_.holdtick) {  // a second went by while held
        s_.holdtick = 0;
        tick_second();
      }
      if (s_.roundseconds) {  // to the nearest minute
        s_.roundseconds = 0;
        if (s_.secondhi >= 3) tick_minute();
        s_.secondlo = s_.secondhi = 0;
      }
      break;
    }
    case 14:
      s_.irqmask = d & 1;
      s_.irqduty = (d >> 1) & 1;
      s_.irqperiod = (d >> 2) & 3;
      break;
    default:
      s_.pause = d & 1;
      s_.stop = (d >> 1) & 1;
      s_.atime = (d >> 2) & 1;
      s_.test = (d >> 3) & 1;
      if (s_.atime) s_.meridian = 0;
      else s_.hourhi &= 1;
      if (s_.pause) s_.secondlo = s_.secondhi = 0;
      break;
  }
}

// --- the battery-backed file -------------------------------------------------

// "NRTC", version 2, the registers' fields (one byte each), then at 40 the
// host time (seconds since 1970, local) when it was written.
void EpsonRtc::encode_file() {
  u8 f[kFileSize] = {'N', 'R', 'T', 'C', 2};
  const u8 fields[] = {s_.secondlo, s_.secondhi, s_.batteryfailure, s_.minutelo, s_.minutehi, s_.resync,
                       s_.hourlo,   s_.hourhi,   s_.meridian,       s_.daylo,    s_.dayhi,    s_.dayram,
                       s_.monthlo,  s_.monthhi,  s_.monthram,       s_.yearlo,   s_.yearhi,   s_.weekday,
                       s_.hold,     s_.calendar, s_.irqflag,        s_.roundseconds, s_.irqmask, s_.irqduty,
                       s_.irqperiod, s_.pause,   s_.stop,           s_.atime,    s_.test,     s_.holdtick};
  static_assert(sizeof(fields) <= 35);
  for (size_t i = 0; i < sizeof(fields); ++i) f[5 + i] = fields[i];
  const u64 t = u64(host_seconds());
  for (int i = 0; i < 8; ++i) f[40 + i] = u8(t >> (8 * i));
  for (size_t i = 0; i < kFileSize; ++i) file_[i] = shadow_[i] = f[i];
}

void EpsonRtc::apply_file_if_changed() {
  bool changed = false;
  for (size_t i = 0; i < kFileSize; ++i) changed = changed || file_[i] != shadow_[i];
  if (!changed) return;
  const u8* f = file_;
  if (f[0] == 'N' && f[1] == 'R' && f[2] == 'T' && f[3] == 'C' && f[4] == 2) {
    u8* fields[] = {&s_.secondlo, &s_.secondhi, &s_.batteryfailure, &s_.minutelo, &s_.minutehi, &s_.resync,
                    &s_.hourlo,   &s_.hourhi,   &s_.meridian,       &s_.daylo,    &s_.dayhi,    &s_.dayram,
                    &s_.monthlo,  &s_.monthhi,  &s_.monthram,       &s_.yearlo,   &s_.yearhi,   &s_.weekday,
                    &s_.hold,     &s_.calendar, &s_.irqflag,        &s_.roundseconds, &s_.irqmask, &s_.irqduty,
                    &s_.irqperiod, &s_.pause,   &s_.stop,           &s_.atime,    &s_.test,     &s_.holdtick};
    static constexpr u8 kMask[] = {15, 7, 1, 15, 7, 1, 15, 3, 1, 15, 3, 1, 15, 1, 3, 15, 15, 7,
                                   1,  1, 1, 1,  1,  1, 3,  1, 1, 1,  1, 1};
    for (size_t i = 0; i < sizeof(kMask); ++i) *fields[i] = f[5 + i] & kMask[i];
    u64 saved = 0;
    for (int i = 0; i < 8; ++i) saved |= u64(f[40 + i]) << (8 * i);
    // The time that went by while Nukora was closed (days at a time, then seconds).
    s64 gone = host_seconds() - s64(saved);
    if (gone > 0 && !s_.pause && !s_.stop) {
      if (gone > s64(200) * 366 * 86400) gone = s64(200) * 366 * 86400;
      for (; gone >= 86400; gone -= 86400) tick_day();
      for (; gone > 0; --gone) tick_second();
    }
  }
  encode_file();  // (what is now true; a file that is not this version's is replaced)
}

void EpsonRtc::serialize(Archive& ar) {
  ar.io(s_);
  encode_file();  // (the file follows the state; the frontend saves it if it changed)
}

}  // namespace emu::snes
