#pragma once
#include <memory>
#include <string>

#include "common/archive.h"
#include "nes/core/cartridge.h"

namespace emu::nes {

// Cartridge-side logic: bank switching, cartridge RAM, mirroring control,
// and (later) IRQ sources such as the MMC3 scanline counter.
class Mapper {
 public:
  explicit Mapper(CartData& cart) : cart_(cart) {}
  virtual ~Mapper() = default;

  virtual const char* name() const = 0;
  virtual void reset() {}

  // CPU bus, $4020-$FFFF. Returns true if the cartridge drives the bus; if
  // false the bus keeps its open-bus value. `cpu_peek` must be free of side
  // effects (it serves the debugger and trace logger).
  virtual bool cpu_peek(u16 addr, u8& value) const = 0;
  virtual bool cpu_read(u16 addr, u8& value) { return cpu_peek(addr, value); }
  virtual void cpu_write(u16 addr, u8 value) = 0;

  // PPU pattern-table space, $0000-$1FFF. Nametables are the PPU's job; it
  // asks mirroring() how to fold them.
  virtual u8 ppu_read(u16 addr) = 0;
  virtual void ppu_write(u16 addr, u8 value) = 0;
  virtual Mirroring mirroring() const { return cart_.header.mirroring; }

  // Saves cartridge RAM by default; mappers with registers extend it.
  virtual void serialize(Archive& ar);

 protected:
  CartData& cart_;
};

std::unique_ptr<Mapper> create_mapper(CartData& cart, std::string& error);

}  // namespace emu::nes
