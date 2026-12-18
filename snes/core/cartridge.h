// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

enum class Region : u8 { Ntsc, Pal };

// A SNES cartridge: the ROM, its battery RAM, and how both appear in the
// 24-bit address space. The memory map comes from the internal header, found
// by scoring the three places it can be (LoROM $7FC0, HiROM $FFC0, ExHiROM
// $40FFC0) the way most emulators do. Carts with coprocessors are recognised
// here; the Snes adds the chips (Super FX, DSP-1..4, SA-1,
// S-DD1, SPC7110, OBC-1, CX4, ST010/ST011).
class Cartridge {
 public:
  enum class Map : u8 { LoRom, HiRom, ExHiRom };

  // `data`: the file; a 512-byte copier header (size % 1024 == 512) is dropped.
  bool load(std::vector<u8> data, std::string& error);

  // The cartridge's answer to an address, or false (nothing there: open bus).
  bool read(u32 addr, u8& value) const;
  bool write(u32 addr, u8 value);  // false: nothing there

  Map map() const { return map_; }
  Region region() const { return region_; }
  bool fast_rom() const { return fast_rom_; }  // the header asks for 6-clock ROM in banks $80+
  const std::string& title() const { return title_; }
  u8 chipset() const { return chipset_; }       // header $FFD6
  bool has_coprocessor() const { return (chipset_ & 0x0F) >= 0x03; }  // (DSP, SuperFX, SA-1, ...)
  bool super_fx() const { return has_coprocessor() && (chipset_ >> 4) == 0x1; }
  // $FFBF: which custom chip ($Fx chipsets): 0 SPC7110, 1 ST010/011, 2 ST018, $10 CX4.
  u8 custom_chip() const {
    const int at = header_ - 1;
    return at >= 0 && size_t(at) < rom_.size() ? rom_[size_t(at)] : 0xFF;
  }
  bool spc7110() const { return has_coprocessor() && (chipset_ >> 4) == 0xF && custom_chip() == 0x00; }
  bool spc7110_rtc() const { return spc7110() && chipset_ == 0xF9; }
  // The ST010 (F1 ROC II) and ST011 (Hayazashi Nidan Morita Shougi): uPD96050s; told apart by title.
  bool st01x() const { return has_coprocessor() && (chipset_ >> 4) == 0xF && custom_chip() == 0x01; }
  int st_number() const {
    if (!st01x()) return 0;
    const bool shogi = title_.find("MORIT") != std::string::npos || title_.find("SHOUGI") != std::string::npos;
    return shogi ? 11 : 10;
  }
  bool cx4() const { return has_coprocessor() && (chipset_ >> 4) == 0xF && custom_chip() == 0x10; }
  bool obc1() const { return has_coprocessor() && (chipset_ >> 4) == 0x2; }
  bool sdd1() const { return has_coprocessor() && (chipset_ >> 4) == 0x4; }
  bool sa1() const { return has_coprocessor() && (chipset_ >> 4) == 0x3; }
  // The uPD7725 DSPs: the header says "DSP"; which one, only the game's title tells.
  bool nec_dsp() const { return has_coprocessor() && (chipset_ >> 4) == 0x0; }
  int dsp_number() const {  // 1-4 (0: not a DSP cartridge)
    if (!nec_dsp()) return 0;
    if (title_.find("DUNGEON MASTER") != std::string::npos) return 2;
    if (title_.rfind("SD", 0) == 0 && title_.size() >= 2 && title_.substr(title_.size() - 2) == "GX") return 3;
    if (title_.find("TOP GEAR 3000") != std::string::npos || title_.find("TG3000") != std::string::npos) return 4;
    return 1;
  }
  const std::vector<u8>& rom() const { return rom_; }
  std::vector<u8>& sram() { return sram_; }
  int header_offset() const { return header_; }  // where the header was found (in the ROM)

  void serialize(Archive& ar) { ar.io(sram_); }

 private:
  int score_header(u32 offset) const;
  u32 rom_offset(u32 addr, bool& ok) const;
  static u32 mirror(u32 addr, u32 size);

  std::vector<u8> rom_;
  std::vector<u8> sram_;
  Map map_ = Map::LoRom;
  Region region_ = Region::Ntsc;
  bool fast_rom_ = false;
  u8 chipset_ = 0;
  int header_ = 0x7FC0;
  std::string title_;
};

}  // namespace emu::snes
