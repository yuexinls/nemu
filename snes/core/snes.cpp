// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/snes.h"

namespace emu::snes {

bool Snes::load(std::vector<u8> rom, std::string& error, std::optional<Region> region) {
  if (!cart_.load(std::move(rom), error)) return false;
  gsu_ = cart_.super_fx() ? std::make_unique<Gsu>(cart_.rom(), cart_.sram()) : nullptr;
  nec_.reset();
  spc7110_ = cart_.spc7110() ? std::make_unique<Spc7110>(cart_.rom(), cart_.sram(), cart_.spc7110_rtc()) : nullptr;
  cx4_.reset();
  if (cart_.cx4()) {
    if (dsp_firmware_.size() < 3072) {
      error = "this game needs the CX4 chip's data ROM (cx4.rom, 3 KiB)";
      return false;
    }
    cx4_ = std::make_unique<Cx4>(cart_.rom(), cart_.sram());
    cx4_->set_data_rom(dsp_firmware_);
  }
  obc1_ = cart_.obc1() ? std::make_unique<Obc1>(cart_.sram()) : nullptr;
  sdd1_ = cart_.sdd1() ? std::make_unique<Sdd1>(cart_.rom()) : nullptr;
  sa1_ = cart_.sa1() ? std::make_unique<Sa1>(cart_.rom(), cart_.sram()) : nullptr;
  if (cart_.nec_dsp()) {
    if (dsp_firmware_.empty()) {
      error = "this game needs the DSP-" + std::to_string(cart_.dsp_number()) + " chip's firmware";
      return false;
    }
    nec_ = std::make_unique<Upd7725>();
    if (!nec_->load_firmware(dsp_firmware_, error)) {
      nec_.reset();
      return false;
    }
    const bool big = cart_.rom().size() > 0x100000;
    if (cart_.dsp_number() == 4) nec_map_ = {0x30, 0x3F, 0x8000, 0xFFFF, 0x4000};
    else if (cart_.map() != Cartridge::Map::LoRom) nec_map_ = {0x00, 0x1F, 0x6000, 0x7FFF, 0x1000};
    else if (big) nec_map_ = {0x60, 0x6F, 0x0000, 0x7FFF, 0x4000};
    else nec_map_ = {0x20, 0x3F, 0x8000, 0xFFFF, 0x4000};
  }
  if (cart_.st01x()) {  // a uPD96050: ST010 at 11 MHz, ST011 at 15 MHz
    const int n = cart_.st_number();
    if (dsp_firmware_.empty()) {
      error = "this game needs the ST0" + std::to_string(n) + " chip's firmware";
      return false;
    }
    nec_ = std::make_unique<Upd7725>();
    if (!nec_->load_firmware(dsp_firmware_, error, true, n == 11 ? 15'000'000 : 11'000'000)) {
      nec_.reset();
      return false;
    }
    nec_map_ = {0x60, 0x67, 0x0000, 0x3FFF, 0x0001};
  }
  region_ = region.value_or(cart_.region());
  power();
  return true;
}

void Snes::power() {
  wram_.fill(0x55);  // (hardware: whatever the DRAM held; bsnes' choice)
  wram_addr_ = 0;
  ppu_.power();
  apu_.power(region_);
  cpu_.power(region_);
  if (gsu_) gsu_->power();
  if (nec_) nec_->power();
  if (sa1_) sa1_->power(region_ == Region::Pal);
  if (sdd1_) sdd1_->power();
  if (spc7110_) spc7110_->power();
  if (obc1_) obc1_->power();
  if (cx4_) cx4_->power();
}

void Snes::reset() {
  wram_addr_ = 0;
  ppu_.reset();
  apu_.catch_up(cpu_.clock());
  apu_.reset();
  cpu_.reset();
  if (gsu_) {
    gsu_->reset();
    gsu_->run_until(cpu_.clock());  // (its clock joins the CPU's)
    cpu_.set_cart_irq(false);
  }
  if (nec_) {
    sync_nec();
    nec_->reset();
  }
  if (sdd1_) sdd1_->reset();
  if (spc7110_) spc7110_->reset();
  if (obc1_) obc1_->power();
  if (cx4_) {
    sync_cx4();
    cx4_->reset();
    cpu_.set_cart_irq(false);
  }
  if (sa1_) {
    sync_sa1();
    sa1_->reset();
    cpu_.set_cart_irq(false);
  }
}

void Snes::run_frame() {
  apu_.dsp().output().clear();  // (afterwards: this frame's samples)
  const u64 frame = cpu_.frames();
  while (cpu_.frames() == frame) cpu_.core().step();
  apu_.catch_up(cpu_.clock());
}

u8 Snes::read_a_bus(u32 addr, u8 open_bus) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) return wram_[(bank & 1) << 16 | a];
  if (!(bank & 0x40)) {  // banks $00-$3F, $80-$BF: the system area below $8000
    if (a < 0x2000) return wram_[a];
    if (a >= 0x2100 && a < 0x2200) return read_b(u8(a), open_bus);
    if (a >= 0x4000 && a < 0x4400) {
      if (a == 0x4016 || a == 0x4017 || (a >= 0x4200 && a < 0x4220) || a >= 0x4300) return cpu_.io_read(u16(a));
      return open_bus;
    }
  }
  if (gsu_) return gsu_read(addr, open_bus);
  if (obc1_ && !(bank & 0x40) && a >= 0x6000 && a < 0x8000) return obc1_->read(u16(a));
  if (cx4_ && !(bank & 0x40)) {
    if (a >= 0x6000 && a < 0x8000) {
      sync_cx4();
      return cx4_->read(u16(a), open_bus);
    }
  }
  if (cx4_ && (((bank & 0x40) == 0 && a >= 0x8000) || bank >= 0xC0)) {  // ROM, while the CX4 has the bus
    sync_cx4();
    if (cx4_->rom_blocked()) return cx4_->blocked_rom_read(addr, open_bus);
  }
  if (spc7110_) {
    u8 v;
    return spc7110_->read(addr, v) ? v : open_bus;
  }
  if (sdd1_) {
    u8 v;
    if (!(bank & 0x40) && a >= 0x4800 && a < 0x4810) return sdd1_->io_read(u16(a), v) ? v : open_bus;
    if (sdd1_->read(addr, v)) return v;
    return cart_.read(addr, v) ? v : open_bus;  // (battery RAM)
  }
  if (sa1_) {
    if (Sa1::shared(addr)) sync_sa1();
    u8 v;
    return sa1_->snes_read(addr, v) ? v : open_bus;
  }
  bool sr;
  if (nec_ && nec_ram_at(addr)) {
    sync_nec();
    return nec_->read_dp(u16(addr & 0xFFF));
  }
  if (nec_ && nec_at(addr, sr)) {
    sync_nec();
    return sr ? nec_->read_sr() : nec_->read_dr();
  }
  u8 v;
  return cart_.read(addr, v) ? v : open_bus;
}

u8 Snes::gsu_read(u32 addr, u8 open_bus) {
  const u32 bank = (addr >> 16) & 0x7F, a = addr & 0xFFFF;
  if (bank < 0x40 && a >= 0x3000 && a < 0x3500) {
    sync_gsu();
    const u8 v = gsu_->read_io(u16(a), open_bus);
    cpu_.set_cart_irq(gsu_->irq());
    return v;
  }
  if ((bank < 0x40 && a >= 0x8000) || (bank >= 0x40 && bank < 0x60)) {
    if (gsu_->go()) sync_gsu();
    if (gsu_->owns_rom()) return Gsu::rom_pattern(a);  // (the vectors point into WRAM)
    const auto& rom = cart_.rom();
    if (rom.empty()) return open_bus;
    const u32 off = bank < 0x40 ? bank * 0x8000 + (a & 0x7FFF) : (bank - 0x40) * 0x10000 + a;
    return rom[off % rom.size()];
  }
  const bool low = bank < 0x40 && a >= 0x6000 && a < 0x8000;
  if (low || bank == 0x70 || bank == 0x71) {
    sync_gsu();
    auto& ram = cart_.sram();
    if (gsu_->owns_ram() || ram.empty()) return open_bus;
    const u32 off = low ? a - 0x6000 : (bank & 1) << 16 | a;
    return ram[off % ram.size()];
  }
  return open_bus;
}

void Snes::gsu_write(u32 addr, u8 data) {
  const u32 bank = (addr >> 16) & 0x7F, a = addr & 0xFFFF;
  if (bank < 0x40 && a >= 0x3000 && a < 0x3500) {
    sync_gsu();
    gsu_->write_io(u16(a), data);
    cpu_.set_cart_irq(gsu_->irq());
    return;
  }
  const bool low = bank < 0x40 && a >= 0x6000 && a < 0x8000;
  if (low || bank == 0x70 || bank == 0x71) {
    sync_gsu();
    auto& ram = cart_.sram();
    if (gsu_->owns_ram() || ram.empty()) return;
    const u32 off = low ? a - 0x6000 : (bank & 1) << 16 | a;
    ram[off % ram.size()] = data;
  }
}

void Snes::write_a(u32 addr, u8 data) {
  const u32 bank = addr >> 16, a = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) {
    wram_[(bank & 1) << 16 | a] = data;
    return;
  }
  if (!(bank & 0x40)) {
    if (a < 0x2000) {
      wram_[a] = data;
      return;
    }
    if (a >= 0x2100 && a < 0x2200) {
      write_b(u8(a), data);
      return;
    }
    if (a >= 0x4000 && a < 0x4400) {
      if (sdd1_ && a >= 0x4300) sdd1_->dma_write(u16(a), data);  // (it watches the DMA registers)
      if (a == 0x4016 || (a >= 0x4200 && a < 0x4220) || a >= 0x4300) cpu_.io_write(u16(a), data);
      return;
    }
  }
  if (gsu_) {
    gsu_write(addr, data);
    return;
  }
  if (sa1_) {
    if (Sa1::shared(addr)) {
      sync_sa1();
      sa1_->snes_write(addr, data);
      cpu_.set_cart_irq(sa1_->snes_irq());
    }
    return;
  }
  if (cx4_ && !(bank & 0x40) && a >= 0x6000 && a < 0x8000) {
    sync_cx4();
    cx4_->write(u16(a), data);
    cpu_.set_cart_irq(cx4_->irq());
    return;
  }
  if (obc1_ && !(bank & 0x40) && a >= 0x6000 && a < 0x8000) {
    obc1_->write(u16(a), data);
    return;
  }
  if (spc7110_) {
    spc7110_->write(addr, data);
    return;
  }
  if (sdd1_ && !(bank & 0x40) && sdd1_->io_write(u16(a), data)) return;
  bool sr;
  if (nec_ && nec_ram_at(addr)) {
    sync_nec();
    nec_->write_dp(u16(addr & 0xFFF), data);
    return;
  }
  if (nec_ && nec_at(addr, sr)) {
    sync_nec();
    if (!sr) nec_->write_dr(data);
    return;
  }
  cart_.write(addr, data);
}

u8 Snes::read_b(u8 reg, u8 open_bus) {
  if (reg < 0x40) return ppu_.read(reg, open_bus);
  if (reg < 0x80) return apu_.cpu_read(reg & 3, cpu_.clock());
  if (reg == 0x80) {  // WMDATA
    const u8 v = wram_[wram_addr_];
    wram_addr_ = (wram_addr_ + 1) & 0x1FFFF;
    return v;
  }
  return open_bus;  // ($2181-$2183 are write-only; $2184-$21FF: nothing)
}

void Snes::write_b(u8 reg, u8 data) {
  if (reg < 0x40) {
    ppu_.write(reg, data);
    return;
  }
  if (reg < 0x80) {
    apu_.cpu_write(reg & 3, data, cpu_.clock());
    return;
  }
  switch (reg) {
    case 0x80:
      wram_[wram_addr_] = data;
      wram_addr_ = (wram_addr_ + 1) & 0x1FFFF;
      break;
    case 0x81: wram_addr_ = (wram_addr_ & 0x1FF00) | data; break;
    case 0x82: wram_addr_ = (wram_addr_ & 0x100FF) | u32(data) << 8; break;
    case 0x83: wram_addr_ = (wram_addr_ & 0x0FFFF) | u32(data & 1) << 16; break;
    default: break;
  }
}

void Snes::serialize(Archive& ar) {
  cart_.serialize(ar);
  ar.io(wram_);
  ar.io(wram_addr_);
  ppu_.serialize(ar);
  cpu_.serialize(ar);
  apu_.serialize(ar);
  if (gsu_) gsu_->serialize(ar);
  if (nec_) nec_->serialize(ar);
  if (sa1_) sa1_->serialize(ar);
  if (sdd1_) sdd1_->serialize(ar);
  if (obc1_) obc1_->serialize(ar);
  if (cx4_) cx4_->serialize(ar);
  if (spc7110_) spc7110_->serialize(ar);
}

}  // namespace emu::snes
