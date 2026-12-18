// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/upd7725.h"

#include <bit>

namespace emu::snes {

namespace {

// SR bits.
constexpr u16 kRqm = 1 << 15, kDrs = 1 << 12, kDrc = 1 << 10;

}  // namespace

bool Upd7725::load_firmware(const std::vector<u8>& data, std::string& error, bool upd96050, u32 hz) {
  const size_t want = upd96050 ? kFirmwareSize96050 : kFirmwareSize;
  if (data.size() != want) {
    error = "the firmware should be " + std::to_string(want) + " bytes, not " + std::to_string(data.size());
    return false;
  }
  static_assert(std::endian::native == std::endian::little, "data_ram_bytes() assumes a little-endian host");
  big_ = upd96050;
  hz_ = hz;
  pc_mask_ = big_ ? 0x3FFF : 0x7FF;
  rp_mask_ = big_ ? 0x7FF : 0x3FF;
  dp_mask_ = big_ ? 0x7FF : 0xFF;
  stack_depth_ = big_ ? 16 : 4;
  const size_t words = big_ ? 16384 : 2048, data_words = big_ ? 2048 : 1024;
  program_.fill(0);
  data_rom_.fill(0);
  for (size_t i = 0; i < words; ++i)
    program_[i] = u32(data[i * 3]) | u32(data[i * 3 + 1]) << 8 | u32(data[i * 3 + 2]) << 16;
  const size_t base = words * 3;
  for (size_t i = 0; i < data_words; ++i) data_rom_[i] = u16(data[base + i * 2] | data[base + i * 2 + 1] << 8);
  return true;
}

void Upd7725::power() {
  ram_.fill(0);
  stack_.fill(0);
  pc_ = 0;
  rp_ = rp_mask_;
  dp_ = 0;
  a_ = b_ = tr_ = trb_ = k_ = l_ = m_ = n_ = 0;
  dr_ = sr_ = so_ = si_ = 0;
  fa_ = fb_ = Flags{};
  cycles_ = 0;
}

// DR: 16 bits as two bytes (DRS says which is next) unless DRC asks for 8.
// The second byte (or the only one) hands DR back to the DSP (RQM off).
u8 Upd7725::read_dr() {
  if (sr_ & kDrc) {
    sr_ &= u16(~kRqm);
    return u8(dr_);
  }
  if (!(sr_ & kDrs)) {
    sr_ |= kDrs;
    return u8(dr_);
  }
  sr_ &= u16(~(kRqm | kDrs));
  return u8(dr_ >> 8);
}

void Upd7725::write_dr(u8 data) {
  if (sr_ & kDrc) {
    sr_ &= u16(~kRqm);
    dr_ = u16((dr_ & 0xFF00) | data);
    return;
  }
  if (!(sr_ & kDrs)) {
    sr_ |= kDrs;
    dr_ = u16((dr_ & 0xFF00) | data);
    return;
  }
  sr_ &= u16(~(kRqm | kDrs));
  dr_ = u16(data << 8 | (dr_ & 0x00FF));
}

void Upd7725::run_until(u64 master, double master_hz) {
  const u64 target = u64(double(master) * (double(hz_) / master_hz));
  while (cycles_ < target) step();
}

void Upd7725::step() {
  const u32 op = program_[pc_ & pc_mask_];
  pc_ = u16((pc_ + 1) & pc_mask_);
  switch (op >> 22) {
    case 0: exec_op(op); break;  // OP
    case 1:                      // RT: OP, then return
      exec_op(op);
      pc_ = u16(stack_[0] & pc_mask_);
      for (int i = 0; i + 1 < stack_depth_; ++i) stack_[size_t(i)] = stack_[size_t(i) + 1];
      break;
    case 2: exec_jp(op); break;
    default: exec_ld(u16(op >> 6), int(op & 15)); break;  // LD
  }
  // The multiplier: K x L, signed, ready by the next instruction.
  const s32 p = s32(s16(k_)) * s32(s16(l_));
  m_ = u16(p >> 15);
  n_ = u16(p << 1);
  ++cycles_;
}

void Upd7725::exec_op(u32 op) {
  const int pselect = (op >> 20) & 3, alu = (op >> 16) & 15, asl = (op >> 15) & 1;
  const int dpl = (op >> 13) & 3, dphm = (op >> 9) & 15, rpdcr = (op >> 8) & 1;
  const int src = (op >> 4) & 15, dst = op & 15;

  u16 idb = 0;
  switch (src) {
    case 0: idb = trb_; break;
    case 1: idb = a_; break;
    case 2: idb = b_; break;
    case 3: idb = tr_; break;
    case 4: idb = dp_; break;
    case 5: idb = rp_; break;
    case 6: idb = data_rom_[rp_ & rp_mask_]; break;
    case 7: idb = u16(0x8000 - (fa_.s1 ? 1 : 0)); break;  // SGN: the saturation value
    case 8:
      idb = dr_;
      sr_ |= kRqm;  // (reading DR asks the SNES for the next)
      break;
    case 9: idb = dr_; break;
    case 10: idb = sr_; break;
    case 11:
    case 12: idb = si_; break;
    case 13: idb = k_; break;
    case 14: idb = l_; break;
    default: idb = ram_[dp_ & dp_mask_]; break;
  }

  if (alu) {
    u16 p = 0;
    switch (pselect) {
      case 0: p = ram_[dp_ & dp_mask_]; break;
      case 1: p = idb; break;
      case 2: p = m_; break;
      default: p = n_; break;
    }
    const u16 q = asl ? b_ : a_;
    Flags f = asl ? fb_ : fa_;
    const bool c = asl ? fa_.c : fb_.c;  // (the carry in comes from the other accumulator)
    u16 r = 0;
    switch (alu) {
      case 1: r = q | p; break;
      case 2: r = q & p; break;
      case 3: r = q ^ p; break;
      case 4: r = u16(q - p); break;
      case 5: r = u16(q + p); break;
      case 6: r = u16(q - p - (c ? 1 : 0)); break;
      case 7: r = u16(q + p + (c ? 1 : 0)); break;
      case 8: r = u16(q - 1), p = 1; break;
      case 9: r = u16(q + 1), p = 1; break;
      case 10: r = u16(~q); break;
      case 11: r = u16((q >> 1) | (q & 0x8000)); break;  // SHR1 (arithmetic)
      case 12: r = u16((q << 1) | (c ? 1 : 0)); break;   // SHL1
      case 13: r = u16((q << 2) | 3); break;             // SHL2
      case 14: r = u16((q << 4) | 15); break;            // SHL4
      default: r = u16((q << 8) | (q >> 8)); break;      // XCHG
    }
    f.z = r == 0;
    f.s0 = r & 0x8000;
    if (!f.ov1) f.s1 = f.s0;
    switch (alu) {
      case 4: case 5: case 6: case 7: case 8: case 9:
        if (alu & 1) {  // additions
          f.ov0 = ((q ^ r) & (p ^ r) & 0x8000) != 0;
          f.c = r < q || (alu == 7 && c && r == q);
        } else {        // subtractions
          f.ov0 = ((q ^ r) & (q ^ p) & 0x8000) != 0;
          f.c = r > q || (alu == 6 && c && r == q);
        }
        // OV1: an overflow not yet undone by one the other way; S1 the true sign.
        if (f.ov0) {
          f.s1 = f.ov1 ^ !(r & 0x8000);
          f.ov1 = !f.ov1;
        }
        break;
      case 11:
        f.c = q & 1;
        f.ov0 = f.ov1 = false;
        break;
      case 12:
        f.c = q >> 15;
        f.ov0 = f.ov1 = false;
        break;
      default:
        f.c = f.ov0 = f.ov1 = false;
        break;
    }
    if (asl) b_ = r, fb_ = f;
    else a_ = r, fa_ = f;
  }

  exec_ld(idb, dst);

  if (dst != 4) {  // (DP as the move's destination keeps the moved value)
    switch (dpl) {
      // (Bits 8-10 of the uPD96050's DP clear here, as bsnes has it.)
      case 1: dp_ = u16((dp_ & 0xF0) | ((dp_ + 1) & 0x0F)); break;
      case 2: dp_ = u16((dp_ & 0xF0) | ((dp_ - 1) & 0x0F)); break;
      case 3: dp_ = u16(dp_ & 0xF0); break;
      default: break;
    }
    dp_ = u16((dp_ ^ (dphm << 4)) & dp_mask_);
  }
  if (rpdcr && dst != 5) rp_ = u16((rp_ - 1) & rp_mask_);
}

void Upd7725::exec_jp(u32 op) {
  const int brch = (op >> 13) & 0x1FF;
  // The address: 11 bits, then (uPD96050) 2 bank bits, and the top bit of
  // the current address (LJMP/LCALL clear it, HJMP/HCALL set it).
  const u16 na = u16((op >> 2) & 0x7FF), bank = u16(op & 3);
  const u16 jp = u16(((pc_ & 0x2000) | bank << 11 | na) & pc_mask_);
  auto call = [&](u16 to) {
    for (int i = stack_depth_ - 1; i > 0; --i) stack_[size_t(i)] = stack_[size_t(i) - 1];
    stack_[0] = pc_;
    pc_ = u16(to & pc_mask_);
  };
  bool take = false;
  switch (brch) {
    case 0x000: pc_ = u16(so_ & pc_mask_); return;          // JMPSO
    case 0x100: pc_ = u16(jp & ~0x2000); return;            // JMP (LJMP)
    case 0x101: pc_ = u16((jp | 0x2000) & pc_mask_); return;  // HJMP
    case 0x140: call(u16(jp & ~0x2000)); return;            // CALL (LCALL)
    case 0x141: call(u16(jp | 0x2000)); return;             // HCALL
    case 0x080: take = !fa_.c; break;
    case 0x082: take = fa_.c; break;
    case 0x084: take = !fb_.c; break;
    case 0x086: take = fb_.c; break;
    case 0x088: take = !fa_.z; break;
    case 0x08A: take = fa_.z; break;
    case 0x08C: take = !fb_.z; break;
    case 0x08E: take = fb_.z; break;
    case 0x090: take = !fa_.ov0; break;
    case 0x092: take = fa_.ov0; break;
    case 0x094: take = !fb_.ov0; break;
    case 0x096: take = fb_.ov0; break;
    case 0x098: take = !fa_.ov1; break;
    case 0x09A: take = fa_.ov1; break;
    case 0x09C: take = !fb_.ov1; break;
    case 0x09E: take = fb_.ov1; break;
    case 0x0A0: take = !fa_.s0; break;
    case 0x0A2: take = fa_.s0; break;
    case 0x0A4: take = !fb_.s0; break;
    case 0x0A6: take = fb_.s0; break;
    case 0x0A8: take = !fa_.s1; break;
    case 0x0AA: take = fa_.s1; break;
    case 0x0AC: take = !fb_.s1; break;
    case 0x0AE: take = fb_.s1; break;
    case 0x0B0: take = (dp_ & 0x0F) == 0x00; break;
    case 0x0B1: take = (dp_ & 0x0F) != 0x00; break;
    case 0x0B2: take = (dp_ & 0x0F) == 0x0F; break;
    case 0x0B3: take = (dp_ & 0x0F) != 0x0F; break;
    case 0x0B4: take = true; break;  // JNSIAK, JNSOAK: (no serial device on SNES
    case 0x0B8: take = true; break;  // boards: never acknowledged)
    case 0x0BC: take = !(sr_ & kRqm); break;  // JNRQM
    case 0x0BE: take = sr_ & kRqm; break;     // JRQM
    default: break;
  }
  if (take) pc_ = jp;
}

void Upd7725::exec_ld(u16 id, int dst) {
  switch (dst) {
    case 1: a_ = id; break;
    case 2: b_ = id; break;
    case 3: tr_ = id; break;
    case 4: dp_ = u16(id & dp_mask_); break;
    case 5: rp_ = u16(id & rp_mask_); break;
    case 6:
      dr_ = id;
      sr_ |= kRqm;  // (a result for the SNES)
      break;
    case 7: sr_ = u16((sr_ & 0x907C) | (id & ~0x907C)); break;
    case 8: {  // SO, least significant bit first
      u16 v = 0;
      for (int i = 0; i < 16; ++i)
        if (id & (1 << i)) v = u16(v | (0x8000 >> i));
      so_ = v;
      break;
    }
    case 9: so_ = id; break;
    case 10: k_ = id; break;
    case 11:
      k_ = id;
      l_ = data_rom_[rp_ & rp_mask_];
      break;
    case 12:
      l_ = id;
      k_ = ram_[(dp_ | 0x40) & dp_mask_];
      break;
    case 13: l_ = id; break;
    case 14: trb_ = id; break;
    case 15: ram_[dp_ & dp_mask_] = id; break;
    default: break;
  }
}

void Upd7725::serialize(Archive& ar) {
  // (A uPD7725's state as before the uPD96050 joined: 256 RAM words, 4 stack
  // levels, an 8-bit DP.)
  for (size_t i = 0; i < (big_ ? ram_.size() : 256); ++i) ar.io(ram_[i]);
  for (size_t i = 0; i < size_t(stack_depth_); ++i) ar.io(stack_[i]);
  ar.io(pc_);
  ar.io(rp_);
  if (big_) {
    ar.io(dp_);
  } else {
    u8 dp = u8(dp_);
    ar.io(dp);
    dp_ = dp;
  }
  ar.io(a_);
  ar.io(b_);
  ar.io(tr_);
  ar.io(trb_);
  ar.io(k_);
  ar.io(l_);
  ar.io(m_);
  ar.io(n_);
  ar.io(dr_);
  ar.io(sr_);
  ar.io(so_);
  ar.io(si_);
  ar.io(fa_);
  ar.io(fb_);
  ar.io(cycles_);
}

}  // namespace emu::snes
