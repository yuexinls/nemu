// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/spc7110.h"

namespace emu::snes {

void Spc7110::power() {
  const State keep = s_;  // (the RTC's time survives)
  s_ = State{};
  s_.second = keep.second;
  s_.minute = keep.minute;
  s_.hour = keep.hour;
  s_.day = keep.day;
  s_.month = keep.month;
  s_.year = keep.year;
  s_.weekday = keep.weekday;
  s_.rtc_clock = keep.rtc_clock;
  s_.last_master = 0;
}

void Spc7110::reset() {
  const u64 last = s_.last_master;
  power();
  s_.last_master = last;
}

// --- memory ------------------------------------------------------------------

u8 Spc7110::prom_read(u32 offset) const {
  const u32 size = rom_.size() < 0x100000 ? u32(rom_.size()) : 0x100000;
  return size ? rom_[offset % size] : 0;
}

// The data ROM follows the program ROM. $4834's low bits give its size (1, 2
// or 4 MiB, or 8); outside a size below 8 MiB, bit 22 reads 0.
u8 Spc7110::datarom_read(u32 addr) const {
  if (rom_.size() <= 0x100000) return 0;
  const u32 size = 1u << (s_.r4834 & 3);
  const u32 mask = 0x100000 * size - 1;
  if ((s_.r4834 & 3) != 3 && (addr & 0x400000)) return 0;
  const u32 dsize = u32(rom_.size() - 0x100000);
  return rom_[0x100000 + (addr & mask) % dsize];
}

// `addr`: $00-$3F:xxxx for both $00-$3F/$80-$BF:8000+ and $C0-$FF.
u8 Spc7110::mcurom_read(u32 addr) const {
  const u32 window = (addr >> 20) & 3;
  if (window == 0) return prom_read(addr & 0xFFFFF);
  const u8 page = window == 1 ? s_.r4831 : window == 2 ? s_.r4832 : s_.r4833;
  return datarom_read(u32(page & 7) << 20 | (addr & 0xFFFFF));
}

bool Spc7110::read(u32 addr, u8& value) {
  const u32 bank = (addr >> 16) & 0xFF, a = addr & 0xFFFF;
  if (!(bank & 0x40)) {
    if (a >= 0x4800 && a < 0x4840) {
      value = io_read(u16(a));
      return true;
    }
    if (a >= 0x4840 && a < 0x4843) {
      if (!has_rtc_) return false;
      value = rtc_io_read(u16(a));
      return true;
    }
    if (a >= 0x6000 && a < 0x8000) {
      if (!(s_.r4830 & 0x80) || ram_.empty()) return false;
      value = ram_[(a & 0x1FFF) % ram_.size()];
      return true;
    }
    if (a >= 0x8000) {
      value = mcurom_read((bank & 0x3F) << 16 | a);
      return true;
    }
    return false;
  }
  if ((bank & 0xC0) == 0xC0) {
    value = mcurom_read(addr & 0x3FFFFF);
    return true;
  }
  if (bank == 0x50 || bank == 0x58) {  // the decompressed data, as $4800
    value = io_read(0x4800);
    return true;
  }
  return false;
}

bool Spc7110::write(u32 addr, u8 data) {
  const u32 bank = (addr >> 16) & 0xFF, a = addr & 0xFFFF;
  if (bank & 0x40) return false;
  if (a >= 0x4800 && a < 0x4840) {
    io_write(u16(a), data);
    return true;
  }
  if (a >= 0x4840 && a < 0x4843) {
    if (!has_rtc_) return false;
    rtc_io_write(u16(a), data);
    return true;
  }
  if (a >= 0x6000 && a < 0x8000) {
    if ((s_.r4830 & 0x80) && !ram_.empty()) ram_[(a & 0x1FFF) % ram_.size()] = data;
    return true;
  }
  return false;
}

// --- registers ---------------------------------------------------------------

u8 Spc7110::io_read(u16 addr) {
  switch (addr) {
    case 0x4800: {  // the decompressed data; the length counter counts down
      const u16 counter = u16((s_.r4809 | s_.r480a << 8) - 1);
      s_.r4809 = u8(counter);
      s_.r480a = u8(counter >> 8);
      return dcu_read();
    }
    case 0x4801: return s_.r4801;
    case 0x4802: return s_.r4802;
    case 0x4803: return s_.r4803;
    case 0x4804: return s_.r4804;
    case 0x4805: return s_.r4805;
    case 0x4806: return s_.r4806;
    case 0x4807: return s_.r4807;
    case 0x4809: return s_.r4809;
    case 0x480A: return s_.r480a;
    case 0x480B: return s_.r480b;
    case 0x480C: return s_.r480c;
    case 0x4810: {
      const u8 v = s_.r4810;
      data_port_increment_4810();
      return v;
    }
    case 0x4811: return s_.r4811;
    case 0x4812: return s_.r4812;
    case 0x4813: return s_.r4813;
    case 0x4814: return s_.r4814;
    case 0x4815: return s_.r4815;
    case 0x4816: return s_.r4816;
    case 0x4817: return s_.r4817;
    case 0x4818: return s_.r4818;
    case 0x481A: data_port_increment(3); return 0x00;
    case 0x4820: return s_.r4820;
    case 0x4821: return s_.r4821;
    case 0x4822: return s_.r4822;
    case 0x4823: return s_.r4823;
    case 0x4824: return s_.r4824;
    case 0x4825: return s_.r4825;
    case 0x4826: return s_.r4826;
    case 0x4827: return s_.r4827;
    case 0x4828: return s_.r4828;
    case 0x4829: return s_.r4829;
    case 0x482A: return s_.r482a;
    case 0x482B: return s_.r482b;
    case 0x482C: return s_.r482c;
    case 0x482D: return s_.r482d;
    case 0x482E: return s_.r482e;
    case 0x482F: return s_.r482f;
    case 0x4830: return s_.r4830;
    case 0x4831: return s_.r4831;
    case 0x4832: return s_.r4832;
    case 0x4833: return s_.r4833;
    case 0x4834: return s_.r4834;
    default: return 0x00;
  }
}

void Spc7110::io_write(u16 addr, u8 data) {
  switch (addr) {
    case 0x4801: s_.r4801 = data; break;
    case 0x4802: s_.r4802 = data; break;
    case 0x4803: s_.r4803 = data; break;
    case 0x4804:
      s_.r4804 = data;
      dcu_load_address();
      break;
    case 0x4805: s_.r4805 = data; break;
    case 0x4806:  // starts decompressing (ready at once here)
      s_.r4806 = data;
      s_.r480c &= 0x7F;
      dcu_begin();
      break;
    case 0x4807: s_.r4807 = data; break;
    case 0x4809: s_.r4809 = data; break;
    case 0x480A: s_.r480a = data; break;
    case 0x480B: s_.r480b = data & 0x03; break;
    case 0x4811: s_.r4811 = data; break;
    case 0x4812: s_.r4812 = data; break;
    case 0x4813:
      s_.r4813 = data;
      data_port_read();
      break;
    case 0x4814:
      s_.r4814 = data;
      data_port_increment(1);
      break;
    case 0x4815:
      s_.r4815 = data;
      if (s_.r4818 & 2) data_port_read();
      data_port_increment(2);
      break;
    case 0x4816: s_.r4816 = data; break;
    case 0x4817: s_.r4817 = data; break;
    case 0x4818:
      s_.r4818 = data & 0x7F;
      data_port_read();
      break;
    case 0x4820: s_.r4820 = data; break;
    case 0x4821: s_.r4821 = data; break;
    case 0x4822: s_.r4822 = data; break;
    case 0x4823: s_.r4823 = data; break;
    case 0x4824: s_.r4824 = data; break;
    case 0x4825:
      s_.r4825 = data;
      s_.r482f |= 0x81;
      alu_multiply();
      break;
    case 0x4826: s_.r4826 = data; break;
    case 0x4827:
      s_.r4827 = data;
      s_.r482f |= 0x80;
      alu_divide();
      break;
    case 0x482E: s_.r482e = data & 0x01; break;
    case 0x4830: s_.r4830 = data & 0x87; break;
    case 0x4831: s_.r4831 = data & 0x07; break;
    case 0x4832: s_.r4832 = data & 0x07; break;
    case 0x4833: s_.r4833 = data & 0x07; break;
    case 0x4834: s_.r4834 = data & 0x07; break;
    default: break;
  }
}

// --- the decompression unit ----------------------------------------------------

void Spc7110::dcu_load_address() {
  const u32 table = s_.r4801 | s_.r4802 << 8 | u32(s_.r4803) << 16;
  const u32 address = table + (u32(s_.r4804) << 2);
  s_.dcu_mode = datarom_read(address);
  s_.dcu_address = u32(datarom_read(address + 1)) << 16 | u32(datarom_read(address + 2)) << 8 | datarom_read(address + 3);
}

void Spc7110::dcu_begin() {
  if (s_.dcu_mode > 2) return;  // (mode 3 is not valid)
  dec_init(s_.dcu_mode, s_.dcu_address);
  dec_decode();
  u32 seek = (s_.r480b & 2) ? u32(s_.r4805 | s_.r4806 << 8) : 0;
  while (seek--) dec_decode();
  s_.r480c |= 0x80;
  s_.dcu_offset = 0;
}

// A tile at a time: at its first byte, 8 rows decoded (with $4807 rows
// skipped between them when $480B bit 0 says so).
u8 Spc7110::dcu_read() {
  if (!(s_.r480c & 0x80)) return 0x00;
  const u32 tilesize = 8u << s_.dcu_mode;
  if (s_.dcu_offset == 0) {
    for (u32 row = 0; row < 8; ++row) {
      const u32 r = s_.result;
      switch (s_.bpp) {
        case 1: s_.dcu_tile[row] = u8(r); break;
        case 2:
          s_.dcu_tile[row * 2 + 0] = u8(r);
          s_.dcu_tile[row * 2 + 1] = u8(r >> 8);
          break;
        default:
          s_.dcu_tile[row * 2 + 0] = u8(r);
          s_.dcu_tile[row * 2 + 1] = u8(r >> 8);
          s_.dcu_tile[row * 2 + 16] = u8(r >> 16);
          s_.dcu_tile[row * 2 + 17] = u8(r >> 24);
          break;
      }
      u32 seek = (s_.r480b & 1) ? s_.r4807 : 1u;
      while (seek--) dec_decode();
    }
  }
  const u8 v = s_.dcu_tile[s_.dcu_offset++];
  s_.dcu_offset &= tilesize - 1;
  return v;
}

namespace {

enum : u32 { kMps = 0, kLps = 1 };
enum : u32 { kHalf = 0x55, kMax = 0xFF };

// The model: the more probable symbol's probability, and the next state
// after renormalising on an MPS, an LPS.
struct ModelState {
  u8 probability;
  u8 next[2];
};
constexpr ModelState kEvolution[53] = {
    {0x5a, {1, 1}},   {0x25, {2, 6}},   {0x11, {3, 8}},   {0x08, {4, 10}},  {0x03, {5, 12}},  {0x01, {5, 15}},

    {0x5a, {7, 7}},   {0x3f, {8, 19}},  {0x2c, {9, 21}},  {0x20, {10, 22}}, {0x17, {11, 23}}, {0x11, {12, 25}},
    {0x0c, {13, 26}}, {0x09, {14, 28}}, {0x07, {15, 29}}, {0x05, {16, 31}}, {0x04, {17, 32}}, {0x03, {18, 34}},
    {0x02, {5, 35}},

    {0x5a, {20, 20}}, {0x48, {21, 39}}, {0x3a, {22, 40}}, {0x2e, {23, 42}}, {0x26, {24, 44}}, {0x1f, {25, 45}},
    {0x19, {26, 46}}, {0x15, {27, 25}}, {0x11, {28, 26}}, {0x0e, {29, 26}}, {0x0b, {30, 27}}, {0x09, {31, 28}},
    {0x08, {32, 29}}, {0x07, {33, 30}}, {0x05, {34, 31}}, {0x04, {35, 33}}, {0x04, {36, 33}}, {0x03, {37, 34}},
    {0x02, {38, 35}}, {0x02, {5, 36}},

    {0x58, {40, 39}}, {0x4d, {41, 47}}, {0x43, {42, 48}}, {0x3b, {43, 49}}, {0x34, {44, 50}}, {0x2e, {45, 51}},
    {0x29, {46, 44}}, {0x25, {24, 45}},

    {0x56, {48, 47}}, {0x4f, {49, 47}}, {0x47, {50, 48}}, {0x41, {51, 49}}, {0x3c, {52, 50}}, {0x37, {43, 51}},
};

// Packed big-endian pixels to bitplanes: odd bits to the low half, even to
// the high half.
u32 deinterleave(u64 data, u32 bits) {
  data = data & ((u64(1) << bits) - 1);
  data = 0x5555555555555555ull & (data << bits | data >> 1);
  data = 0x3333333333333333ull & (data | data >> 1);
  data = 0x0f0f0f0f0f0f0f0full & (data | data >> 2);
  data = 0x00ff00ff00ff00ffull & (data | data >> 4);
  data = 0x0000ffff0000ffffull & (data | data >> 8);
  return u32(data | data >> 16);
}

// The colour list: `nibble` to the front.
u64 move_to_front(u64 list, u32 nibble) {
  u64 mask = ~u64(15);
  for (u32 n = 0; n < 64; n += 4, mask <<= 4) {
    if ((list >> n & 15) != nibble) continue;
    return (list & mask) + (list << 4 & ~mask) + nibble;
  }
  return list;
}

}  // namespace

void Spc7110::dec_init(u32 mode, u32 origin) {
  for (auto& root : s_.context)
    for (auto& node : root) node = {0, 0};
  s_.bpp = 1u << mode;
  s_.offset = origin;
  s_.bits = 8;
  s_.range = kMax + 1;
  s_.input = datarom_read(s_.offset++);
  s_.input = u16(s_.input << 8 | datarom_read(s_.offset++));
  s_.output = 0;
  s_.pixels = 0;
  s_.colormap = 0xfedcba9876543210ull;
}

// Eight pixels.
void Spc7110::dec_decode() {
  const u32 bpp = s_.bpp;
  for (u32 pixel = 0; pixel < 8; ++pixel) {
    u64 map = s_.colormap;
    u32 diff = 0;
    if (bpp > 1) {
      // The pixels to the left (a), above (b) and above-left... as the
      // packed history holds them.
      const u32 pa = u32(bpp == 2 ? s_.pixels >> 2 & 3 : s_.pixels & 15);
      const u32 pb = u32(bpp == 2 ? s_.pixels >> 14 & 3 : s_.pixels >> 28 & 15);
      const u32 pc = u32(bpp == 2 ? s_.pixels >> 16 & 3 : s_.pixels >> 32 & 15);
      if (pa != pb || pb != pc) {
        const u32 match = pa ^ pb ^ pc;
        diff = 4;
        if ((match ^ pc) == 0) diff = 3;
        if ((match ^ pb) == 0) diff = 2;
        if ((match ^ pa) == 0) diff = 1;
      }
      s_.colormap = move_to_front(s_.colormap, pa);
      map = move_to_front(map, pc);
      map = move_to_front(map, pb);
      map = move_to_front(map, pa);
    }
    for (u32 plane = 0; plane < bpp; ++plane) {
      const u32 bit = bpp > 1 ? 1u << plane : 1u << (pixel & 3);
      const u32 history = (bit - 1) & s_.output;
      u32 set = 0;
      if (bpp == 1) set = pixel >= 4;
      if (bpp == 2) set = diff;
      if (plane >= 2 && history <= 1) set = diff;
      Context& ctx = s_.context[set][bit + history - 1];
      const ModelState& model = kEvolution[ctx.prediction];
      const u8 lps_offset = u8(s_.range - model.probability);
      const u32 symbol = s_.input >= (u32(lps_offset) << 8) ? 1 : 0;
      s_.output = u8(s_.output << 1 | (symbol ^ ctx.swap));
      if (symbol == kMps) {
        s_.range = lps_offset;
      } else {
        s_.range = u16(s_.range - lps_offset);
        s_.input = u16(s_.input - (u32(lps_offset) << 8));
      }
      while (s_.range <= kMax / 2) {
        ctx.prediction = model.next[symbol];
        s_.range = u16(s_.range << 1);
        s_.input = u16(s_.input << 1);
        if (--s_.bits == 0) {
          s_.bits = 8;
          s_.input = u16(s_.input + datarom_read(s_.offset++));
        }
      }
      if (symbol == kLps && model.probability > kHalf) ctx.swap ^= 1;
    }
    u32 index = s_.output & ((1u << bpp) - 1);
    if (bpp == 1) index ^= u32(s_.pixels >> 15 & 1);
    s_.pixels = s_.pixels << bpp | (map >> (4 * index) & 15);
  }
  if (bpp == 1) s_.result = u32(s_.pixels);
  if (bpp == 2) s_.result = deinterleave(s_.pixels, 16);
  if (bpp == 4) s_.result = deinterleave(deinterleave(s_.pixels, 32), 32);
}

// --- the data port ---------------------------------------------------------------

void Spc7110::data_port_read() {
  const u32 offset = data_offset();
  u32 adjust = (s_.r4818 & 2) ? data_adjust() : 0;
  if (s_.r4818 & 8) adjust = u32(s32(s16(adjust)));
  s_.r4810 = datarom_read((offset + adjust) & 0xFFFFFF);
}

void Spc7110::data_port_increment_4810() {
  const u32 offset = data_offset();
  u32 stride = (s_.r4818 & 1) ? data_stride() : 1;
  u32 adjust = data_adjust();
  if (s_.r4818 & 4) stride = u32(s32(s16(stride)));
  if (s_.r4818 & 8) adjust = u32(s32(s16(adjust)));
  if (!(s_.r4818 & 16)) set_data_offset(offset + stride);
  else set_data_adjust(adjust + stride);
  data_port_read();
}

// $4818 bits 5-6: which of $4814 (1), $4815 (2), $481A reads (3) adds the
// offset to the pointer.
void Spc7110::data_port_increment(int which) {
  if ((s_.r4818 >> 5) != which) return;
  const u32 offset = data_offset();
  u32 adjust = data_adjust();
  if (s_.r4818 & 8) adjust = u32(s32(s16(adjust)));
  set_data_offset(offset + adjust);
  data_port_read();
}

// --- arithmetic ------------------------------------------------------------------

void Spc7110::alu_multiply() {
  u32 result;
  if (s_.r482e & 1) {
    const s32 a = s16(s_.r4824 | s_.r4825 << 8), b = s16(s_.r4820 | s_.r4821 << 8);
    result = u32(a * b);
  } else {
    result = u32(s_.r4824 | s_.r4825 << 8) * u32(s_.r4820 | s_.r4821 << 8);
  }
  s_.r4828 = u8(result);
  s_.r4829 = u8(result >> 8);
  s_.r482a = u8(result >> 16);
  s_.r482b = u8(result >> 24);
  s_.r482f &= 0x7F;
}

void Spc7110::alu_divide() {
  const u32 dividend_u = s_.r4820 | s_.r4821 << 8 | u32(s_.r4822) << 16 | u32(s_.r4823) << 24;
  const u32 divisor_u = s_.r4826 | s_.r4827 << 8;
  u32 quotient;
  u16 remainder;
  if (s_.r482e & 1) {
    const s64 dividend = s32(dividend_u), divisor = s16(divisor_u);
    if (divisor) {
      quotient = u32(dividend / divisor);
      remainder = u16(dividend % divisor);
    } else {
      quotient = 0;
      remainder = u16(dividend);
    }
  } else {
    if (divisor_u) {
      quotient = dividend_u / divisor_u;
      remainder = u16(dividend_u % divisor_u);
    } else {
      quotient = 0;
      remainder = u16(dividend_u);
    }
  }
  s_.r4828 = u8(quotient);
  s_.r4829 = u8(quotient >> 8);
  s_.r482a = u8(quotient >> 16);
  s_.r482b = u8(quotient >> 24);
  s_.r482c = u8(remainder);
  s_.r482d = u8(remainder >> 8);
  s_.r482f &= 0x7F;
}

// --- the RTC-4513 ----------------------------------------------------------------

namespace {
enum RtcState : u8 { kMode, kSeek, kRead, kWrite };

int days_in_month(int month, int year) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2 && year % 4 == 0) return 29;
  return kDays[(month - 1) % 12];
}
}  // namespace

void Spc7110::set_time(s64 t) {
  s64 days = t / 86400, secs = t % 86400;
  if (secs < 0) {
    secs += 86400;
    --days;
  }
  s_.second = u8(secs % 60);
  s_.minute = u8(secs / 60 % 60);
  s_.hour = u8(secs / 3600);
  s_.weekday = u8(((days % 7) + 11) % 7);  // 1970-01-01 was a Thursday (4)
  // Civil date from days since 1970 (Howard Hinnant's algorithm).
  const s64 z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
  const s64 doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const s64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const s64 d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  const s64 y = yoe + era * 400 + (m <= 2);
  s_.day = u8(d);
  s_.month = u8(m);
  s_.year = u8(y % 100);
  s_.rtc_clock = 0;
}

void Spc7110::advance(u64 master, bool pal) {
  const u64 rate = pal ? 21281370 : 21477272;
  if (master < s_.last_master) s_.last_master = master;
  s_.rtc_clock += master - s_.last_master;
  s_.last_master = master;
  while (s_.rtc_clock >= rate) {
    s_.rtc_clock -= rate;
    if (!s_.hold && !s_.pause && !s_.stop) rtc_tick_second();
  }
}

void Spc7110::rtc_tick_second() {
  if (++s_.second < 60) return;
  s_.second = 0;
  if (++s_.minute < 60) return;
  s_.minute = 0;
  if (++s_.hour < 24) return;
  s_.hour = 0;
  s_.weekday = u8((s_.weekday + 1) % 7);
  if (!s_.calendar) return;
  if (++s_.day <= days_in_month(s_.month, s_.year)) return;
  s_.day = 1;
  if (++s_.month <= 12) return;
  s_.month = 1;
  s_.year = u8((s_.year + 1) % 100);
}

u8 Spc7110::rtc_io_read(u16 addr) {
  switch (addr) {
    case 0x4840: return s_.rtc_select;
    case 0x4841:
      if (s_.rtc_select != 1) return 0;
      if (s_.rtc_state == kWrite) return s_.rtc_mdr;
      if (s_.rtc_state != kRead) return 0;
      return rtc_read(s_.rtc_offset++ & 15);
    default: return 0x80;  // $4842: ready (always, here)
  }
}

void Spc7110::rtc_io_write(u16 addr, u8 data) {
  data &= 15;
  if (addr == 0x4840) {
    s_.rtc_select = data;
    if (data != 1) {
      s_.rtc_state = kMode;
      s_.rtc_offset = 0;
    }
    return;
  }
  if (addr != 0x4841 || s_.rtc_select != 1) return;
  switch (s_.rtc_state) {
    case kMode:
      if (data != 0x03 && data != 0x0C) return;
      s_.rtc_state = kSeek;
      s_.rtc_mdr = data;
      break;
    case kSeek:
      s_.rtc_state = s_.rtc_mdr == 0x03 ? kRead : kWrite;
      s_.rtc_offset = data;
      s_.rtc_mdr = data;
      break;
    case kWrite:
      rtc_write(s_.rtc_offset++ & 15, data);
      s_.rtc_mdr = data;
      break;
    default: break;
  }
}

// Sixteen BCD nibbles: seconds, minutes, hours, day, month, year (low, high),
// weekday, then the control registers D, E, F.
u8 Spc7110::rtc_read(u8 i) {
  u8 hour = s_.hour;
  bool pm = false;
  if (!s_.atime) {
    pm = hour >= 12;
    hour %= 12;
  }
  switch (i) {
    case 0: return s_.second % 10;
    case 1: return u8(s_.second / 10);
    case 2: return s_.minute % 10;
    case 3: return u8(s_.minute / 10 | s_.resync << 3);
    case 4: return hour % 10;
    case 5: return u8(hour / 10 | (s_.atime ? 0 : pm) << 2 | s_.resync << 3);
    case 6: return s_.day % 10;
    case 7: return u8(s_.day / 10 | s_.dayram << 2 | s_.resync << 3);
    case 8: return s_.month % 10;
    case 9: return u8(s_.month / 10 | s_.monthram << 1 | s_.resync << 3);
    case 10: return s_.year % 10;
    case 11: return u8(s_.year / 10);
    case 12: return u8(s_.weekday | s_.resync << 3);
    case 13: {
      const bool flag = s_.irqflag && !s_.irqmask;
      s_.irqflag = false;
      return u8(s_.hold | s_.calendar << 1 | flag << 2 | s_.roundseconds << 3);
    }
    case 14: return u8(s_.irqmask | s_.irqduty << 1 | s_.irqperiod << 2);
    default: return u8(s_.pause | s_.stop << 1 | s_.atime << 2 | s_.test << 3);
  }
}

void Spc7110::rtc_write(u8 i, u8 d) {
  auto set_lo = [](u8& v, u8 n) { v = u8(v / 10 * 10 + (n < 10 ? n : 9)); };
  auto set_hi = [](u8& v, u8 n) { v = u8(n * 10 + v % 10); };
  switch (i) {
    case 0: set_lo(s_.second, d); break;
    case 1: set_hi(s_.second, d & 7); break;
    case 2: set_lo(s_.minute, d); break;
    case 3: set_hi(s_.minute, d & 7); break;
    case 4:
    case 5: {
      u8 h12 = s_.atime ? s_.hour : u8(s_.hour % 12);
      bool pm = s_.hour >= 12;
      if (i == 4) set_lo(h12, d);
      else {
        set_hi(h12, s_.atime ? (d & 3) : (d & 1));
        if (!s_.atime) pm = d & 4;
      }
      s_.hour = u8(s_.atime ? h12 % 24 : h12 % 12 + (pm ? 12 : 0));
      break;
    }
    case 6: set_lo(s_.day, d); break;
    case 7:
      set_hi(s_.day, d & 3);
      s_.dayram = (d >> 2) & 1;
      break;
    case 8: set_lo(s_.month, d); break;
    case 9:
      set_hi(s_.month, d & 1);
      s_.monthram = (d >> 1) & 3;
      break;
    case 10: set_lo(s_.year, d); break;
    case 11: set_hi(s_.year, d); break;
    case 12: s_.weekday = d & 7; break;
    case 13:
      s_.hold = d & 1;
      s_.calendar = d & 2;
      s_.roundseconds = d & 8;
      if (s_.roundseconds) {
        if (s_.second >= 30) {
          s_.second = 59;
          rtc_tick_second();
        } else {
          s_.second = 0;
        }
        s_.roundseconds = false;
      }
      break;
    case 14:
      s_.irqmask = d & 1;
      s_.irqduty = d & 2;
      s_.irqperiod = (d >> 2) & 3;
      break;
    default:
      s_.pause = d & 1;
      s_.stop = d & 2;
      s_.atime = d & 4;
      s_.test = d & 8;
      if (s_.pause) {
        s_.second = 0;
        s_.rtc_clock = 0;
      }
      break;
  }
}

void Spc7110::serialize(Archive& ar) { ar.io(s_); }

}  // namespace emu::snes
