// Copyright (c) 2026 Nemu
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
// this signal processor with different firmware in its masked ROMs. Nemu runs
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
// References: the uPD7725 data sheet's instruction set; bsnes/higan and
// Mesen2 for the flag details (OV1/S1) and the boards' address maps. Nemu's
// own code.
class Upd7725 {
 public:
  static constexpr u32 kHz = 7'600'000;
  static constexpr size_t kFirmwareSize = 2048 * 3 + 1024 * 2;

  // False (and why) if the firmware is not a uPD7725 dump of the right size.
  bool load_firmware(const std::vector<u8>& data, std::string& error);
  void power();
  void reset() {  // (the time so far stays: it runs on from here)
    const u64 c = cycles_;
    power();
    cycles_ = c;
  }

  // The SNES's side: SR (read only) and DR.
  u8 read_sr() const { return u8(sr_ >> 8); }
  u8 read_dr();
  void write_dr(u8 data);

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

  std::array<u32, 2048> program_{};
  std::array<u16, 1024> data_rom_{};
  std::array<u16, 256> ram_{};
  std::array<u16, 4> stack_{};

  u16 pc_ = 0, rp_ = 0x3FF;
  u8 dp_ = 0;
  u16 a_ = 0, b_ = 0, tr_ = 0, trb_ = 0, k_ = 0, l_ = 0, m_ = 0, n_ = 0;
  u16 dr_ = 0, sr_ = 0, so_ = 0, si_ = 0;
  Flags fa_, fb_;
  u64 cycles_ = 0;
};

}  // namespace emu::snes
