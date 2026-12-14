// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/input_map.h"

namespace emu::frontend {

namespace {

u32 key_bits(Key k) {
  switch (k) {
    case Key::Up: case Key::W: return nes_button::Up;
    case Key::Down: case Key::S: return nes_button::Down;
    case Key::Left: case Key::A: return nes_button::Left;
    case Key::Right: case Key::D: return nes_button::Right;
    case Key::X: return nes_button::A;
    case Key::Z: return nes_button::B;
    case Key::Return: return nes_button::Start;
    case Key::RShift: return nes_button::Select;
    default: return 0;
  }
}

u32 pad_bits(PadButton b) {
  switch (b) {
    case PadButton::DpadUp: return nes_button::Up;
    case PadButton::DpadDown: return nes_button::Down;
    case PadButton::DpadLeft: return nes_button::Left;
    case PadButton::DpadRight: return nes_button::Right;
    case PadButton::East: case PadButton::North: return nes_button::A;
    case PadButton::South: case PadButton::West: return nes_button::B;
    case PadButton::Back: return nes_button::Select;
    case PadButton::Start: return nes_button::Start;
    default: return 0;
  }
}

}  // namespace

u32 clean_opposites(u32 mask) {
  using namespace nes_button;
  if ((mask & (Left | Right)) == (Left | Right)) mask &= ~(Left | Right);
  if ((mask & (Up | Down)) == (Up | Down)) mask &= ~(Up | Down);
  return mask;
}

void InputMapper::key(Key k, bool down) { keys_[static_cast<size_t>(k)] = down; }

void InputMapper::pad(int slot, PadButton b, bool down) {
  if (slot < 0 || slot >= kMaxPads) return;
  pads_[slot][static_cast<size_t>(b)] = down;
}

void InputMapper::clear_pad(int slot) {
  if (slot >= 0 && slot < kMaxPads) pads_[slot].fill(false);
}

void InputMapper::clear_all() {
  keys_.fill(false);
  for (auto& p : pads_) p.fill(false);
}

u32 InputMapper::mask(int port) const {
  u32 m = 0;
  if (port == 0)
    for (size_t k = 0; k < keys_.size(); ++k)
      if (keys_[k]) m |= key_bits(static_cast<Key>(k));
  if (port >= 0 && port < kMaxPads)
    for (size_t b = 0; b < pads_[port].size(); ++b)
      if (pads_[port][b]) m |= pad_bits(static_cast<PadButton>(b));
  // Per-source cleaning happens implicitly: opposite directions from any mix
  // of sources cancel.
  return clean_opposites(m);
}

}  // namespace emu::frontend
