// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/nes.h"

#include <algorithm>

namespace emu::nes {

namespace {
constexpr u32 kStateMagic = 0x534E4552;  // "RENS"
constexpr u32 kStateVersion = 5;  // 4: APU channels (M8); 5: M9 DMA/PPU timing state
}  // namespace

Nes::Nes() : cpu_(bus_) {}

bool Nes::load(const u8* data, size_t size, std::string& error) {
  auto cart = Cartridge::load(data, size, options_, error);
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

const SystemInfo& Nes::system() const {
  // NTSC: 12 3/11 MHz pixel clock vs 135/22 MHz square-pixel rate -> 8:7 pixels.
  static const SystemInfo info{"nes", "Nintendo Entertainment System", {"nes"}, 8.0 / 7.0};
  return info;
}

std::vector<PortDesc> Nes::ports() const {
  // North/West double as A/B so that any face-button layout works.
  const DeviceDesc pad{"nes_pad",
                       "Standard controller",
                       {{"A", false, {Role::A, Role::X}},
                        {"B", false, {Role::B, Role::Y}},
                        {"Select", false, {Role::Select}},
                        {"Start", false, {Role::Start}},
                        {"Up", false, {Role::Up}},
                        {"Down", false, {Role::Down}},
                        {"Left", false, {Role::Left}},
                        {"Right", false, {Role::Right}}}};
  return {{"Port 1", {pad}}, {"Port 2", {pad}}};
}

void Nes::set_input(int port, const InputState& state) {
  if (port < 0 || port > 1) return;
  u32 mask = 0;
  for (int i = 0; i < 8; ++i)
    if (state.button(i)) mask |= 1u << i;
  bus_.set_buttons(port, mask);
}

std::vector<MemoryRegion> Nes::memory_regions() {
  std::vector<MemoryRegion> out;
  out.push_back({"ram", "System RAM", bus_.ram(), 0x800, false, "", true, 0x0000});
  if (cart_ && !cart_->prg_ram().empty()) {
    const bool battery = cart_->header().battery;
    out.push_back({"prg_ram", battery ? "Cartridge RAM (battery)" : "Cartridge RAM", cart_->prg_ram().data(),
                   cart_->prg_ram().size(), battery, battery ? "sav" : "", true, 0x6000});
  }
  return out;
}

std::vector<OptionDesc> Nes::options() const {
  return {{"mmc3_irq",
           "MMC3 IRQ counter",
           {"Revision B (most boards)", "Revision A (original MMC3)"},
           options_.mmc3_old_irq ? 1 : 0,
           true},
          {"sprite_limit",
           "Sprites per line",
           {"8 (as the hardware)", "No limit (less flicker)"},
           bus_.ppu().sprite_limit() ? 0 : 1,
           false}};
}

bool Nes::set_option(const std::string& id, int choice) {
  if (id == "mmc3_irq" && (choice == 0 || choice == 1)) {
    options_.mmc3_old_irq = choice == 1;
    return true;
  }
  if (id == "sprite_limit" && (choice == 0 || choice == 1)) {
    bus_.ppu().set_sprite_limit(choice == 0);
    return true;
  }
  return false;
}

}  // namespace emu::nes
