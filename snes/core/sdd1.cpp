// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/sdd1.h"

namespace emu::snes {

void Sdd1::power() { s_ = State{}; }

bool Sdd1::io_read(u16 addr, u8& value) const {
  switch (addr) {
    case 0x4800: value = s_.r4800; return true;
    case 0x4801: value = s_.r4801; return true;
    case 0x4804: value = s_.r4804; return true;
    case 0x4805: value = s_.r4805; return true;
    case 0x4806: value = s_.r4806; return true;
    case 0x4807: value = s_.r4807; return true;
    default: return false;
  }
}

bool Sdd1::io_write(u16 addr, u8 data) {
  switch (addr) {
    case 0x4800: s_.r4800 = data; return true;
    case 0x4801: s_.r4801 = data; return true;
    case 0x4804: s_.r4804 = data & 0x8F; return true;
    case 0x4805: s_.r4805 = data & 0x8F; return true;
    case 0x4806: s_.r4806 = data & 0x8F; return true;
    case 0x4807: s_.r4807 = data & 0x8F; return true;
    default: return false;
  }
}

void Sdd1::dma_write(u16 addr, u8 data) {
  const int n = (addr >> 4) & 7;
  switch (addr & 0x0F) {
    case 2: s_.dma_addr[n] = (s_.dma_addr[n] & 0xFFFF00) | data; break;
    case 3: s_.dma_addr[n] = (s_.dma_addr[n] & 0xFF00FF) | u32(data) << 8; break;
    case 4: s_.dma_addr[n] = (s_.dma_addr[n] & 0x00FFFF) | u32(data) << 16; break;
    case 5: s_.dma_size[n] = u16((s_.dma_size[n] & 0xFF00) | data); break;
    case 6: s_.dma_size[n] = u16((s_.dma_size[n] & 0x00FF) | data << 8); break;
    default: break;
  }
}

u8 Sdd1::mmc_read(u32 addr) const {
  const u8 regs[4] = {s_.r4804, s_.r4805, s_.r4806, s_.r4807};
  return rom_at(u32(regs[(addr >> 20) & 3] & 0x0F) << 20 | (addr & 0xFFFFF));
}

bool Sdd1::read(u32 addr, u8& value) {
  const u32 bank = (addr >> 16) & 0xFF;
  if (!(bank & 0x40)) {  // $00-$3F/$80-$BF
    if (!(addr & 0x8000)) return false;
    u32 b = bank & 0x3F;
    if (b & 0x20) {  // $20-$3F / $A0-$BF folded onto the first MiB by bit 7 of $4805 / $4807
      if (!(bank & 0x80) && (s_.r4805 & 0x80)) b &= 0x1F;
      if ((bank & 0x80) && (s_.r4807 & 0x80)) b &= 0x1F;
    }
    value = rom_at(b << 15 | (addr & 0x7FFF));
    return true;
  }
  if ((bank & 0xC0) != 0xC0) return false;
  if (s_.r4800 & s_.r4801) {
    for (int n = 0; n < 8; ++n) {
      if (!((s_.r4800 & s_.r4801) >> n & 1) || addr != s_.dma_addr[n]) continue;
      // (The S-DD1's DMA is in fixed-address mode: every read is at the source.)
      if (!s_.dma_ready) {
        init(addr);
        s_.dma_ready = true;
      }
      value = decompress();
      if (--s_.dma_size[n] == 0) {
        s_.dma_ready = false;
        s_.r4801 = u8(s_.r4801 & ~(1 << n));
      }
      return true;
    }
  }
  value = mmc_read(addr);
  return true;
}

// --- the decompressor --------------------------------------------------------

namespace {

// The probability estimator's states: the bit generator (Golomb code order)
// to use, the next state after a run of the more probable bit, after one
// ending in the less probable.
struct Evolution {
  u8 code, next_mps, next_lps;
};
constexpr Evolution kEvolution[33] = {
    {0, 25, 25}, {0, 2, 1},   {0, 3, 1},   {0, 4, 2},   {0, 5, 3},   {1, 6, 4},   {1, 7, 5},
    {1, 8, 6},   {1, 9, 7},   {2, 10, 8},  {2, 11, 9},  {2, 12, 10}, {2, 13, 11}, {3, 14, 12},
    {3, 15, 13}, {3, 16, 14}, {3, 17, 15}, {4, 18, 16}, {4, 19, 17}, {5, 20, 18}, {5, 21, 19},
    {6, 22, 20}, {6, 23, 21}, {7, 24, 22}, {7, 24, 23}, {0, 26, 1},  {1, 27, 2},  {2, 28, 4},
    {3, 29, 8},  {4, 30, 12}, {5, 31, 16}, {6, 32, 18}, {7, 24, 22},
};

// A code word 1xxx (n bits after the 1): a run of ~reversed(xxx) more
// probable bits, then one less probable bit.
struct RunCounts {
  u8 v[256] = {};
  constexpr RunCounts() {
    for (int i = 2; i < 256; ++i) {
      int n = 0;
      while ((2 << n) <= i) ++n;  // i in [2^n, 2^(n+1))
      const int rest = ~i & ((1 << n) - 1);
      int rev = 0;
      for (int k = 0; k < n; ++k) rev |= ((rest >> k) & 1) << (n - 1 - k);
      v[i] = u8(rev);
    }
  }
};
constexpr RunCounts kRunCounts;

}  // namespace

void Sdd1::init(u32 addr) {
  s_.in_offset = addr;
  s_.bit_count = 4;  // (the first byte's high nibble is the header)
  for (int n = 0; n < 8; ++n) {
    s_.mps_count[n] = 0;
    s_.lps_index[n] = false;
  }
  for (int n = 0; n < 32; ++n) s_.status[n] = s_.mps[n] = 0;
  const u8 header = mmc_read(addr);
  s_.bitplanes_info = header & 0xC0;
  s_.context_bits_info = header & 0x30;
  s_.bit_number = 0;
  for (u16& p : s_.previous_bits) p = 0;
  switch (s_.bitplanes_info) {
    case 0x00: s_.current_bitplane = 1; break;
    case 0x40: s_.current_bitplane = 7; break;
    case 0x80: s_.current_bitplane = 3; break;
    default: break;
  }
  s_.r0 = 0x01;
}

// The next code word: the next bit, and when it is 1, `length` more.
u8 Sdd1::code_word(u8 length) {
  u8 word = u8(mmc_read(s_.in_offset) << s_.bit_count);
  ++s_.bit_count;
  if (word & 0x80) {
    word = u8(word | mmc_read(s_.in_offset + 1) >> (9 - s_.bit_count));
    s_.bit_count = u8(s_.bit_count + length);
  }
  if (s_.bit_count & 0x08) {
    ++s_.in_offset;
    s_.bit_count &= 0x07;
  }
  return word;
}

u8 Sdd1::bg_bit(int n, bool& end_of_run) {
  if (!(s_.mps_count[n] || s_.lps_index[n])) {
    const u8 word = code_word(u8(n));
    if (word & 0x80) {
      s_.lps_index[n] = true;
      s_.mps_count[n] = kRunCounts.v[word >> (n ^ 7)];
    } else {
      s_.mps_count[n] = u8(1 << n);
    }
  }
  u8 bit;
  if (s_.mps_count[n]) {
    bit = 0;
    --s_.mps_count[n];
  } else {
    bit = 1;
    s_.lps_index[n] = false;
  }
  end_of_run = !(s_.mps_count[n] || s_.lps_index[n]);
  return bit;
}

u8 Sdd1::pem_bit(u8 context) {
  const u8 status = s_.status[context], mps = s_.mps[context];
  const Evolution& e = kEvolution[status];
  bool end_of_run;
  const u8 bit = bg_bit(e.code, end_of_run);
  if (end_of_run) {
    if (bit) {
      if (!(status & 0xFE)) s_.mps[context] ^= 1;
      s_.status[context] = e.next_lps;
    } else {
      s_.status[context] = e.next_mps;
    }
  }
  return bit ^ mps;
}

u8 Sdd1::cm_bit() {
  switch (s_.bitplanes_info) {
    case 0x00: s_.current_bitplane ^= 1; break;
    case 0x40:
      s_.current_bitplane ^= 1;
      if (!(s_.bit_number & 0x7F)) s_.current_bitplane = (s_.current_bitplane + 2) & 7;
      break;
    case 0x80:
      s_.current_bitplane ^= 1;
      if (!(s_.bit_number & 0x7F)) s_.current_bitplane ^= 2;
      break;
    default: s_.current_bitplane = s_.bit_number & 7; break;
  }
  u16& bits = s_.previous_bits[s_.current_bitplane];
  u8 context = u8((s_.current_bitplane & 1) << 4);
  switch (s_.context_bits_info) {
    case 0x00: context |= u8(((bits & 0x01C0) >> 5) | (bits & 0x0001)); break;
    case 0x10: context |= u8(((bits & 0x0180) >> 5) | (bits & 0x0001)); break;
    case 0x20: context |= u8(((bits & 0x00C0) >> 5) | (bits & 0x0001)); break;
    default: context |= u8(((bits & 0x0180) >> 5) | (bits & 0x0003)); break;
  }
  const u8 bit = pem_bit(context);
  bits = u16(bits << 1 | bit);
  ++s_.bit_number;
  return bit;
}

// Bytes in SNES tile order: two bitplanes' rows interleaved (the second
// byte of each pair is kept for the next read), or 8 bits of a pixel.
u8 Sdd1::decompress() {
  if (s_.bitplanes_info != 0xC0) {
    if (s_.r0 == 0) {
      s_.r0 = 0xFF;
      return s_.r2;
    }
    s_.r1 = s_.r2 = 0;
    for (s_.r0 = 0x80; s_.r0; s_.r0 >>= 1) {
      if (cm_bit()) s_.r1 |= s_.r0;
      if (cm_bit()) s_.r2 |= s_.r0;
    }
    return s_.r1;
  }
  s_.r1 = 0;
  for (u8 m = 0x01; m; m <<= 1)
    if (cm_bit()) s_.r1 |= m;
  return s_.r1;
}

void Sdd1::serialize(Archive& ar) { ar.io(s_); }

}  // namespace emu::snes
