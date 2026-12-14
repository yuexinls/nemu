// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/bus.h"

namespace emu::nes {

void Bus::power_on() {
  ram_.fill(0);
  open_bus_ = 0;
  cycles_ = 0;
  nmi_external_ = false;
  irq_mask_ = 0;
  dma_pending_ = false;
  shift_.fill(0);
  strobe_ = false;
  ppu_.power_on();
  apu_.power_on();
}

void Bus::reset() {
  dma_pending_ = false;
  ppu_.reset();
  apu_.reset();
}

// $4016/$4017. D0 is the controller's serial output; the upper bits are not
// driven and keep whatever the CPU's data bus last held (which is why
// `LDA $4016` classically reads $40/$41). While the strobe is high the shift
// register keeps reloading, so every read returns the A button; once it is
// low each read shifts out the next button, and after eight reads the (pulled
// up) line reads 1.
u8 Bus::read_controller(int port) {
  if (strobe_) shift_[port] = buttons_[port];
  const u8 bit = shift_[port] & 1;
  if (!strobe_) shift_[port] = static_cast<u8>((shift_[port] >> 1) | 0x80);
  return static_cast<u8>((open_bus_ & 0xE0) | bit);
}

u8 Bus::read(u16 addr) {
  u8 value = open_bus_;
  if (addr < 0x2000) {
    value = ram_[addr & 0x7FF];
  } else if (addr < 0x4000) {
    value = ppu_.read_reg(addr & 7);
  } else if (addr < 0x4020) {
    if (addr == 0x4015) {
      // Bit 5 is not driven by the APU, and the read does not refresh the
      // CPU's open bus either.
      return static_cast<u8>((apu_.read_status() & 0xDF) | (open_bus_ & 0x20));
    }
    if (addr == 0x4016 || addr == 0x4017) value = read_controller(addr & 1);
    // everything else in $4000-$401F reads open bus
  } else if (cart_) {
    u8 v;
    if (cart_->mapper().cpu_read(addr, v)) value = v;
  }
  open_bus_ = value;
  return value;
}

void Bus::write(u16 addr, u8 value) {
  open_bus_ = value;
  if (addr < 0x2000) {
    ram_[addr & 0x7FF] = value;
  } else if (addr < 0x4000) {
    ppu_.write_reg(addr & 7, value);
  } else if (addr < 0x4020) {
    if (addr == 0x4014) {
      dma_pending_ = true;
      dma_page_ = value;
    } else if (addr == 0x4016) {  // controller strobe; the high-to-low edge latches the buttons
      strobe_ = (value & 1) != 0;
      if (strobe_) shift_ = buttons_;
    } else {
      apu_.write(addr, value, cycles_);
    }
  } else if (cart_) {
    cart_->mapper().cpu_write(addr, value);
  }
}

u8 Bus::peek(u16 addr) const {
  if (addr < 0x2000) return ram_[addr & 0x7FF];
  if (addr < 0x4000) return open_bus_;  // PPU registers have read side effects
  if (addr < 0x4020) return addr == 0x4015 ? apu_.peek_status() : open_bus_;
  u8 v;
  if (cart_ && cart_->mapper().cpu_peek(addr, v)) return v;
  return open_bus_;
}

void Bus::serialize(Archive& ar) {
  ar.io(ram_);
  ar.io(open_bus_);
  ar.io(cycles_);
  ar.io(nmi_external_);
  ar.io(irq_mask_);
  ar.io(dma_pending_);
  ar.io(dma_page_);
  ar.io(buttons_);
  ar.io(shift_);
  ar.io(strobe_);
  ppu_.serialize(ar);
  apu_.serialize(ar);
}

}  // namespace emu::nes
