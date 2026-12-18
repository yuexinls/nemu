// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/cartridge.h"

#include "nes/core/mapper.h"

namespace emu::nes {

namespace {

// NES 2.0 ROM size field: either a plain count of `unit`-byte banks, or (when
// the MSB nibble is 0xF) an exponent-multiplier form for oversized ROMs.
bool nes2_rom_size(u8 lsb, u8 msb_nibble, u32 unit, u64& out) {
  if (msb_nibble == 0x0F) {
    const unsigned exponent = lsb >> 2;
    const unsigned multiplier = (lsb & 3) * 2 + 1;
    if (exponent >= 30) return false;
    out = (u64{1} << exponent) * multiplier;
  } else {
    out = ((u64{msb_nibble} << 8) | lsb) * unit;
  }
  return true;
}

u32 nes2_ram_size(u8 shift) { return shift == 0 ? 0u : (64u << shift); }

}  // namespace

bool parse_ines_header(const u8* d, size_t size, RomHeader& h, std::string& error) {
  if (size < 16) {
    error = "file is too small to contain an iNES header";
    return false;
  }
  if (d[0] != 'N' || d[1] != 'E' || d[2] != 'S' || d[3] != 0x1A) {
    error = "missing iNES magic number (\"NES\\x1A\")";
    return false;
  }

  h = RomHeader{};
  const u8 f6 = d[6];
  const u8 f7 = d[7];
  h.nes2 = (f7 & 0x0C) == 0x08;
  h.battery = (f6 & 0x02) != 0;
  h.trainer = (f6 & 0x04) != 0;
  h.mirroring = (f6 & 0x08) ? Mirroring::FourScreen
                            : ((f6 & 0x01) ? Mirroring::Vertical : Mirroring::Horizontal);

  u64 prg = 0;
  u64 chr = 0;
  if (h.nes2) {
    h.mapper = static_cast<u16>((f6 >> 4) | (f7 & 0xF0) | ((d[8] & 0x0F) << 8));
    h.submapper = d[8] >> 4;
    if (!nes2_rom_size(d[4], d[9] & 0x0F, 16384, prg) ||
        !nes2_rom_size(d[5], d[9] >> 4, 8192, chr)) {
      error = "NES 2.0 ROM size is out of range";
      return false;
    }
    h.prg_ram_size = nes2_ram_size(d[10] & 0x0F);
    h.prg_nvram_size = nes2_ram_size(d[10] >> 4);
    h.chr_ram_size = nes2_ram_size(d[11] & 0x0F);
    h.chr_nvram_size = nes2_ram_size(d[11] >> 4);
  } else {
    // Old dumps often leave junk in bytes 7-15 ("DiskDude!"). If the tail of
    // the header is not clean, only trust the low mapper nibble.
    const bool dirty = (d[12] | d[13] | d[14] | d[15]) != 0;
    h.mapper = static_cast<u16>((f6 >> 4) | (dirty ? 0 : (f7 & 0xF0)));
    prg = u64{d[4]} * 16384;
    chr = u64{d[5]} * 8192;
    // iNES 1 does not say whether RAM exists; 8 KB is the safe assumption
    // (many test ROMs report results through $6000-$7FFF).
    const u32 ram = d[8] ? d[8] * 8192u : 8192u;
    (h.battery ? h.prg_nvram_size : h.prg_ram_size) = ram;
    h.chr_ram_size = chr == 0 ? 8192u : 0u;
  }

  if (prg == 0) {
    error = "cartridge has no PRG ROM";
    return false;
  }
  if (prg > (u64{1} << 30) || chr > (u64{1} << 30)) {
    error = "ROM is unreasonably large";
    return false;
  }
  h.prg_rom_size = static_cast<u32>(prg);
  h.chr_rom_size = static_cast<u32>(chr);

  const u64 needed = 16 + (h.trainer ? 512 : 0) + prg + chr;
  if (size < needed) {
    error = "file is truncated: header promises " + std::to_string(needed) + " bytes, file has " +
            std::to_string(size);
    return false;
  }
  return true;
}

Cartridge::Cartridge() = default;
Cartridge::~Cartridge() = default;

std::unique_ptr<Cartridge> Cartridge::load(const u8* data, size_t size, std::string& error) {
  return load(data, size, MapperOptions{}, error);
}

std::unique_ptr<Cartridge> Cartridge::load(const u8* data, size_t size, const MapperOptions& options,
                                           std::string& error) {
  RomHeader header;
  if (!parse_ines_header(data, size, header, error)) return nullptr;

  std::unique_ptr<Cartridge> cart(new Cartridge());
  CartData& d = cart->data_;
  d.header = header;

  const u8* p = data + 16 + (header.trainer ? 512 : 0);
  d.prg_rom.assign(p, p + header.prg_rom_size);
  p += header.prg_rom_size;
  d.chr_rom.assign(p, p + header.chr_rom_size);
  d.prg_ram.assign(header.prg_ram_size + header.prg_nvram_size, 0);
  if (header.chr_rom_size == 0) d.chr_ram.assign(header.chr_ram_size + header.chr_nvram_size, 0);

  cart->mapper_ = create_mapper(d, options, error);
  if (!cart->mapper_) return nullptr;

  u32 hash = 2166136261u;
  for (u8 b : d.prg_rom) hash = (hash ^ b) * 16777619u;
  for (u8 b : d.chr_rom) hash = (hash ^ b) * 16777619u;
  cart->rom_hash_ = hash;
  return cart;
}

}  // namespace emu::nes
