// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <string>
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The NEC uPD7725 (uPD77C25): the DSP-1, DSP-2, DSP-3 and DSP-4 chips are
// this signal processor with different firmware in its masked ROMs. Nukora runs
// the firmware itself (supplied by the player: 2048 24-bit program words and
// 1024 16-bit data words, 8 KiB, little-endian, as dumped).
//
// 16-bit accumulators A and B with their own flags, a 16x16 multiplier whose
// product (M, N) is ready after every instruction, 256 words of data RAM
// (DP), the data ROM (RP), a 4-level stack, and the data register DR plus
// status SR through which the SNES talks to it (RQM: "ready for the next
// byte"). One instruction per cycle at 7.6 MHz; it runs behind the SNES CPU
// and catches up on each access and at every line end.
//
// The same class runs the uPD96050 (the ST010 and ST011): the same design,
// larger. A 14-bit program counter (16384 words; jumps carry two bank bits
// and the top bit comes from the current address, or is set or cleared by
// the high/low forms), 2048 data ROM words, 2048 words of data RAM, which
// the SNES reads and writes directly (and which the boards keep with a
// battery), a 16-level stack.
//
// References: the uPD7725 data sheet's instruction set; bsnes/higan and
// Mesen2 for the flag details (OV1/S1) and the boards' address maps; bsnes'
// uPD96050 (read as documentation) for that chip's addressing. Nukora's own
// code.
class Upd7725 {
 public:
  static constexpr u32 kHz = 7'600'000;  // (the uPD7725 on the DSP boards)
  static constexpr size_t kFirmwareSize = 2048 * 3 + 1024 * 2;
  static constexpr size_t kFirmwareSize96050 = 16384 * 3 + 2048 * 2;

  // False (and why) if the firmware is not a dump of the right size.
  // `upd96050`: the bigger chip, at `hz` (ST010: 11 MHz, ST011: 15 MHz).
  bool load_firmware(const std::vector<u8>& data, std::string& error, bool upd96050 = false, u32 hz = kHz);
  bool is_upd96050() const { return big_; }
  void power();
  void reset() {  // (the time so far stays: it runs on from here; a uPD96050's data RAM too)
    const u64 c = cycles_;
    const std::array<u16, 2048> ram = ram_;
    power();
    cycles_ = c;
    if (big_) ram_ = ram;
  }

  // The SNES's side: SR (read only) and DR.
  u8 read_sr() const { return u8(sr_ >> 8); }
  u8 read_dr();
  void write_dr(u8 data);
  // The uPD96050's data RAM as the SNES sees it: bytes, little-endian words.
  u8 read_dp(u16 addr) const {
    const u16 w = ram_[(addr >> 1) & 0x7FF];
    return u8(addr & 1 ? w >> 8 : w);
  }
  void write_dp(u16 addr, u8 data) {
    u16& w = ram_[(addr >> 1) & 0x7FF];
    w = u16(addr & 1 ? (w & 0x00FF) | data << 8 : (w & 0xFF00) | data);
  }
  // (Its battery: the 4 KiB as bytes, for the frontend's save file.)
  u8* data_ram_bytes() { return reinterpret_cast<u8*>(ram_.data()); }
  static constexpr size_t kDataRamBytes = 2048 * 2;

  // Runs until `master` SNES master clocks (the CPU's clock), given the master
  // clock's frequency.
  void run_until(u64 master, double master_hz);
  u64 cycles() const { return cycles_; }

  void serialize(Archive& ar);

  // (Tests.)
  u16 sr() const { return sr_; }
  u16 pc() const { return pc_; }

 private:
  struct Flags {
    bool ov0 = false, ov1 = false, z = false, c = false, s0 = false, s1 = false;
  };
  void step();
  void exec_op(u32 op);
  void exec_jp(u32 op);
  void exec_ld(u16 id, int dst);

  std::array<u32, 16384> program_{};
  std::array<u16, 2048> data_rom_{};
  std::array<u16, 2048> ram_{};
  std::array<u16, 16> stack_{};

  bool big_ = false;  // a uPD96050
  u32 hz_ = kHz;
  u16 pc_mask_ = 0x7FF, rp_mask_ = 0x3FF, dp_mask_ = 0xFF;
  int stack_depth_ = 4;
  u16 pc_ = 0, rp_ = 0x3FF;
  u16 dp_ = 0;
  u16 a_ = 0, b_ = 0, tr_ = 0, trb_ = 0, k_ = 0, l_ = 0, m_ = 0, n_ = 0;
  u16 dr_ = 0, sr_ = 0, so_ = 0, si_ = 0;
  Flags fa_, fb_;
  u64 cycles_ = 0;
};

}  // namespace emu::snes
