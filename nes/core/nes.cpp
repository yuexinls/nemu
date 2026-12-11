#include "nes/core/nes.h"

namespace emu::nes {

namespace {
constexpr u32 kStateMagic = 0x534E4552;  // "RENS"
constexpr u32 kStateVersion = 2;
}  // namespace

Nes::Nes() : cpu_(bus_), framebuffer_(kWidth * kHeight, 0) {}

bool Nes::load(const u8* data, size_t size, std::string& error) {
  auto cart = Cartridge::load(data, size, error);
  if (!cart) return false;
  cart_ = std::move(cart);
  bus_.attach(cart_.get());
  bus_.power_on();
  cpu_.power_on();
  return true;
}

void Nes::reset() {
  if (!cart_) return;
  cart_->mapper().reset();
  bus_.reset();
  cpu_.reset();
}

void Nes::run_frame() {
  if (!cart_) return;
  // One frame = until the PPU's frame counter ticks over.
  const u64 start = bus_.ppu().frame();
  while (bus_.ppu().frame() == start) cpu_.step();
}

void Nes::save_state(std::vector<u8>& out) {
  out.clear();
  if (!cart_) return;
  Archive ar(out, Archive::Mode::Save);
  u32 magic = kStateMagic, version = kStateVersion, hash = cart_->rom_hash();
  ar.io(magic);
  ar.io(version);
  ar.io(hash);
  cpu_.serialize(ar);
  bus_.serialize(ar);
  cart_->mapper().serialize(ar);
}

bool Nes::restore(const std::vector<u8>& in) {
  std::vector<u8> copy = in;
  Archive ar(copy, Archive::Mode::Load);
  u32 magic = 0, version = 0, hash = 0;
  ar.io(magic);
  ar.io(version);
  ar.io(hash);
  if (!ar.ok() || magic != kStateMagic || version != kStateVersion || hash != cart_->rom_hash())
    return false;
  cpu_.serialize(ar);
  bus_.serialize(ar);
  cart_->mapper().serialize(ar);
  return ar.ok() && ar.remaining() == 0;
}

bool Nes::load_state(const std::vector<u8>& in) {
  if (!cart_) return false;
  // A failed load must not leave a half-restored machine behind.
  std::vector<u8> backup;
  save_state(backup);
  if (restore(in)) return true;
  restore(backup);
  return false;
}

}  // namespace emu::nes
