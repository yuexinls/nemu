#pragma once
// The frontend's own vocabulary for input, independent of any windowing
// library. The SDL layer translates to and from these; everything else
// (mapping, hotkeys, tests) is plain C++.
namespace emu::frontend {

enum class Key {
  Unknown,
  Up, Down, Left, Right, W, A, S, D,
  Z, X, Return, RShift,
  Escape, Tab, P, R,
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
  Count_  // keep last
};

}  // namespace emu::frontend
