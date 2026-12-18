// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The S-DD1 (Star Ocean, Street Fighter Alpha 2): a ROM bank controller with
// a graphics decompressor between the ROM and the SNES's DMA.
//
// Banks $C0-$FF show four 1 MiB windows ($4804-$4807 pick each one's MiB);
// $00-$3F/$80-$BF:$8000+ are the first 2 MiB, LoROM style ($4805/$4807 bit 7
// fold $20-$3F/$A0-$BF onto $00-$1F). The S-DD1 watches the DMA registers
// ($43x2-$43x6); while a channel's bits are set in both $4800 and $4801, the
// channel's reads of its source address in $C0-$FF return decompressed
// bytes, as many as its byte count; then its $4801 bit clears.
//
// The decompressor: Andreas Naive's description of the algorithm (as bsnes
// and snes9x use it): an input stream of Golomb-coded runs for eight bit
// generators, a probability estimator with 32 contexts and a 33-state
// evolution table, a context model over 2, 4 or 8 bitplanes (or 8-bit
// pixels), and output as SNES tile bytes. Nukora's own code.
class Sdd1 {
 public:
  explicit Sdd1(const std::vector<u8>& rom) : rom_(rom) {}

  void power();
  void reset() { power(); }

  // $4800-$4807 (the SNES's side): false for addresses that are not its.
  bool io_read(u16 addr, u8& value) const;
  bool io_write(u16 addr, u8 data);
  void dma_write(u16 addr, u8 data);  // $43x0-$43xF as the CPU writes them

  // A read of $00-$3F/$80-$BF:$8000+ or $C0-$FF (else false).
  bool read(u32 addr, u8& value);

  void serialize(Archive& ar);

 private:
  u8 mmc_read(u32 addr) const;  // $C0-$FF: through $4804-$4807
  u8 rom_at(u32 offset) const { return rom_.empty() ? 0 : rom_[offset % rom_.size()]; }

  // --- the decompressor ---
  void init(u32 addr);
  u8 decompress();
  u8 cm_bit();
  u8 pem_bit(u8 context);
  u8 bg_bit(int n, bool& end_of_run);
  u8 code_word(u8 length);

  const std::vector<u8>& rom_;
  struct State {
    u8 r4800 = 0, r4801 = 0;
    u8 r4804 = 0, r4805 = 1, r4806 = 2, r4807 = 3;
    u8 pad0[2] = {};  // (explicit gaps: no padding in a save state, see Archive::io)
    u32 dma_addr[8] = {};
    u16 dma_size[8] = {};
    bool dma_ready = false;
    u8 pad1[3] = {};
    // Input manager
    u32 in_offset = 0;
    u8 bit_count = 0;
    // Bit generators
    u8 mps_count[8] = {};
    bool lps_index[8] = {};
    // Probability estimation: per context, status and the more probable bit
    u8 status[32] = {};
    u8 mps[32] = {};
    // Context model
    u8 bitplanes_info = 0, context_bits_info = 0, bit_number = 0, current_bitplane = 0;
    u8 pad2 = 0;
    u16 previous_bits[8] = {};
    // Output logic
    u8 r0 = 0, r1 = 0, r2 = 0;
    u8 pad3[3] = {};
  } s_;
};

}  // namespace emu::snes
