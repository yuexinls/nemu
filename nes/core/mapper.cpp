// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/mapper.h"

namespace emu::nes {

// Factories, one per mappers/*.cpp file.
std::unique_ptr<Mapper> make_nrom(CartData& cart);
std::unique_ptr<Mapper> make_simple_mapper(CartData& cart, std::string& error);  // 2,3,7,11,34,66,78,180
std::unique_ptr<Mapper> make_mmc1(CartData& cart);
std::unique_ptr<Mapper> make_mmc3(CartData& cart, const MapperOptions& options, bool txsrom);
std::unique_ptr<Mapper> make_mmc2(CartData& cart, bool mmc4);
std::unique_ptr<Mapper> make_fme7(CartData& cart);

unsigned Mapper::nametable_page(unsigned table) const {
  switch (mirroring()) {
    case Mirroring::Horizontal: return table >> 1;
    case Mirroring::Vertical: return table & 1;
    case Mirroring::SingleLow: return 0;
    case Mirroring::SingleHigh: return 1;
    case Mirroring::FourScreen: return table;
  }
  return 0;
}

void Mapper::serialize(Archive& ar) {
  ar.io(cart_.prg_ram);
  if (cart_.chr_rom.empty()) ar.io(cart_.chr_ram);
  ar.io(irq_);
}

std::unique_ptr<Mapper> create_mapper(CartData& cart, const MapperOptions& options, std::string& error) {
  switch (cart.header.mapper) {
    case 0: return make_nrom(cart);
    case 1: return make_mmc1(cart);
    case 4: return make_mmc3(cart, options, /*txsrom=*/false);
    case 118: return make_mmc3(cart, options, /*txsrom=*/true);
    case 9: return make_mmc2(cart, /*mmc4=*/false);
    case 10: return make_mmc2(cart, /*mmc4=*/true);
    case 69: return make_fme7(cart);
    case 2: case 3: case 7: case 11: case 28: case 34: case 66: case 78: case 180:
      return make_simple_mapper(cart, error);
    default:
      error = "mapper " + std::to_string(cart.header.mapper) + " is not supported yet";
      return nullptr;
  }
}

}  // namespace emu::nes
