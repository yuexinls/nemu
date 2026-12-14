// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>

#include "common/console.h"
#include "frontend/keys.h"

namespace emu::frontend {

// Maps keyboards and gamepads to the virtual controller's roles (Role in
// common/console.h); a console's DeviceDesc then says which roles drive which
// of its inputs. Nothing here knows any particular console.
//
// Default bindings:
//   keyboard (port 0): arrows or WASD = D-pad, X = A, Z = B, V = X, C = Y,
//                      Q = L, E = R, Return = Start, Right Shift = Select
//   gamepad N (port N): buttons by position (South = B, East = A, West = Y,
//                      North = X, as on a Super Nintendo pad), shoulders = L/R,
//                      triggers = L2/R2, stick clicks = L3/R3, Back = Select,
//                      left stick = StickX/Y, right stick = Stick2X/Y
// With no stick deflected, StickX/Y follow the D-pad (full deflection), so an
// analog-only input is still playable from the keyboard.
class InputMapper {
 public:
  static constexpr int kPorts = 4;
  static constexpr int kMaxPads = 4;
  static constexpr int kTriggerThreshold = 8000;  // a trigger counts as L2/R2 pressed beyond this

  void key(Key k, bool down);
  void pad(int slot, PadButton b, bool down);
  void axis(int slot, PadAxis a, int value);
  void clear_pad(int slot);  // gamepad unplugged: release everything it held
  void clear_all();

  // Whether a button role is held on a port, after opposite directions from
  // any mix of sources cancel (a real D-pad cannot press both; games misbehave
  // when they see it).
  bool held(int port, Role r) const;
  // An axis role's value on a port.
  s16 axis_value(int port, Role r) const;

  // The state of a device plugged into a port, input by input.
  InputState state(int port, const DeviceDesc& device) const;

 private:
  bool raw(int port, Role r) const;  // before opposite-direction cleaning

  std::array<bool, static_cast<size_t>(Key::Count_)> keys_{};
  std::array<std::array<bool, static_cast<size_t>(PadButton::Count_)>, kMaxPads> pads_{};
  std::array<std::array<int, static_cast<size_t>(PadAxis::Count_)>, kMaxPads> axes_{};
};

}  // namespace emu::frontend
