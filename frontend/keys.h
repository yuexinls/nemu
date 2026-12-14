// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The frontend's own vocabulary for input, independent of any windowing
// library. The SDL layer translates to and from these; everything else
// (mapping, hotkeys, tests) is plain C++.
namespace emu::frontend {

enum class Key {
  Unknown,
  Up, Down, Left, Right, W, A, S, D,
  Z, X, C, V, Q, E, Return, RShift,
  Escape, Tab, P, R, M,
  F5, F8, F11, F12,
  Num1, Num2, Num3, Num4,
  Count_  // keep last
};

// Gamepad buttons by physical position (Xbox-style names), as SDL's
// GameController API reports them.
enum class PadButton {
  Unknown,
  South, East, West, North,
  Back, Start,
  DpadUp, DpadDown, DpadLeft, DpadRight,
  LeftShoulder, RightShoulder, LeftStick, RightStick,
  Count_  // keep last
};

// Gamepad axes. Sticks: -32768 (left / up) .. 32767; triggers: 0 .. 32767.
enum class PadAxis { LeftX, LeftY, RightX, RightY, TriggerLeft, TriggerRight, Count_ };

}  // namespace emu::frontend
