#include "nes/core/mapper.h"

namespace emu::nes {

std::unique_ptr<Mapper> make_nrom(CartData& cart);  // mappers/nrom.cpp

void Mapper::serialize(Archive& ar) {
  ar.io(cart_.prg_ram);
  if (cart_.chr_rom.empty()) ar.io(cart_.chr_ram);
}

std::unique_ptr<Mapper> create_mapper(CartData& cart, std::string& error) {
  switch (cart.header.mapper) {
    case 0:
      return make_nrom(cart);
    default:
      error = "mapper " + std::to_string(cart.header.mapper) + " is not supported yet";
      return nullptr;
  }
}

}  // namespace emu::nes
