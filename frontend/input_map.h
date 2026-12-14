// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include "common/types.h"
#include "frontend/keys.h"

namespace emu::frontend {

// NES controller bits, in the order the console's shift register reports them.
namespace nes_button {
constexpr u32 A = 1, B = 2, Select = 4, Start = 8, Up = 16, Down = 32, Left = 64, Right = 128;
}

// A real D-pad cannot press opposite directions at once, and games misbehave
// when they see it (some read it as a different button, some glitch). Cancel
// such pairs, as most emulators do ("SOCD cleaning").
u32 clean_opposites(u32 mask);

// Default bindings:
//   keyboard (player 1): arrows or WASD = D-pad, X = A, Z = B, Return = Start, Right Shift = Select
//   gamepad N (player N+1): D-pad, East/North = A, South/West = B, Back = Select, Start = Start
class InputMapper {
 public:
  static constexpr int kPorts = 2;
  static constexpr int kMaxPads = 4;

  void key(Key k, bool down);
  void pad(int slot, PadButton b, bool down);
  void clear_pad(int slot);  // gamepad unplugged: release everything it held
  void clear_all();

  // Combined, cleaned button mask for a controller port. The keyboard and
  // gamepad 0 both drive port 0; gamepad 1 drives port 1.
  u32 mask(int port) const;

 private:
  std::array<bool, static_cast<size_t>(Key::Count_)> keys_{};
  std::array<std::array<bool, static_cast<size_t>(PadButton::Count_)>, kMaxPads> pads_{};
};

}  // namespace emu::frontend
