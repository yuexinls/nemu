// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <memory>
#include <string>
#include <vector>

#include "common/types.h"

namespace emu::nes {

class Mapper;
struct MapperOptions;

enum class Mirroring : u8 { Horizontal, Vertical, SingleLow, SingleHigh, FourScreen };

// Everything the iNES / NES 2.0 header says about the cartridge.
struct RomHeader {
  bool nes2 = false;
  u16 mapper = 0;
  u8 submapper = 0;
  Mirroring mirroring = Mirroring::Horizontal;
  bool battery = false;
  bool trainer = false;
  u32 prg_rom_size = 0;  // bytes
  u32 chr_rom_size = 0;
  u32 prg_ram_size = 0;
  u32 prg_nvram_size = 0;
  u32 chr_ram_size = 0;
  u32 chr_nvram_size = 0;
};

// Validates the 16-byte header and the file length. Pure function: no I/O.
bool parse_ines_header(const u8* data, size_t size, RomHeader& out, std::string& error);

// Raw cartridge memories, shared between the Cartridge and its Mapper.
struct CartData {
  RomHeader header;
  std::vector<u8> prg_rom;
  std::vector<u8> chr_rom;
  std::vector<u8> prg_ram;  // work RAM + battery RAM, one block
  std::vector<u8> chr_ram;
};

class Cartridge {
 public:
  ~Cartridge();
  static std::unique_ptr<Cartridge> load(const u8* data, size_t size, std::string& error);
  static std::unique_ptr<Cartridge> load(const u8* data, size_t size, const MapperOptions& options, std::string& error);

  const RomHeader& header() const { return data_.header; }
  Mapper& mapper() { return *mapper_; }
  const Mapper& mapper() const { return *mapper_; }
  // FNV-1a over PRG+CHR ROM. Stamped into save states so a state is refused
  // if it is loaded under a different game.
  u32 rom_hash() const { return rom_hash_; }
  // The PRG RAM block if the header says it is battery-backed, else null.
  std::vector<u8>* battery_ram() { return data_.header.battery && !data_.prg_ram.empty() ? &data_.prg_ram : nullptr; }

 private:
  Cartridge();
  CartData data_;
  std::unique_ptr<Mapper> mapper_;
  u32 rom_hash_ = 0;
};

}  // namespace emu::nes
