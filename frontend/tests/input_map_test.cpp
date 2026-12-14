// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/tests/test_util.h"
#include "frontend/input_map.h"

using namespace emu;
using namespace emu::frontend;
namespace b = emu::frontend::nes_button;

int main(int, char**) {
  // --- keyboard bindings ---
  {
    InputMapper m;
    CHECK_EQ(m.mask(0), 0);
    m.key(Key::X, true);
    CHECK_EQ(m.mask(0), b::A);
    m.key(Key::Z, true);
    CHECK_EQ(m.mask(0), b::A | b::B);
    m.key(Key::Return, true);
    m.key(Key::RShift, true);
    CHECK_EQ(m.mask(0), b::A | b::B | b::Start | b::Select);
    m.key(Key::X, false);
    CHECK_EQ(m.mask(0), b::B | b::Start | b::Select);
    CHECK_EQ(m.mask(1), 0);  // the keyboard only drives port 0
  }
  {
    InputMapper m;
    m.key(Key::Escape, true);  // hotkeys and unknown keys are not buttons
    m.key(Key::F5, true);
    m.key(Key::Unknown, true);
    CHECK_EQ(m.mask(0), 0);
  }

  // --- arrows and WASD are interchangeable, and holding either counts ---
  {
    InputMapper m;
    m.key(Key::Up, true);
    m.key(Key::W, true);
    CHECK_EQ(m.mask(0), b::Up);
    m.key(Key::Up, false);
    CHECK_EQ(m.mask(0), b::Up);  // W is still down
    m.key(Key::W, false);
    CHECK_EQ(m.mask(0), 0);
    m.key(Key::A, true);
    m.key(Key::S, true);
    CHECK_EQ(m.mask(0), b::Left | b::Down);
  }

  // --- opposite directions cancel (a real D-pad cannot do both) ---
  CHECK_EQ(clean_opposites(b::Left | b::Right), 0);
  CHECK_EQ(clean_opposites(b::Up | b::Down | b::A), b::A);
  CHECK_EQ(clean_opposites(b::Left | b::Up), b::Left | b::Up);
  {
    InputMapper m;
    m.key(Key::Left, true);
    m.key(Key::Right, true);
    CHECK_EQ(m.mask(0), 0);
    m.key(Key::Right, false);  // releasing one restores the other
    CHECK_EQ(m.mask(0), b::Left);
  }
  {
    InputMapper m;  // the cancel also applies across sources: keyboard Left + pad Right
    m.key(Key::Left, true);
    m.pad(0, PadButton::DpadRight, true);
    CHECK_EQ(m.mask(0), 0);
  }

  // --- gamepads ---
  {
    InputMapper m;
    m.pad(0, PadButton::East, true);
    m.pad(0, PadButton::DpadUp, true);
    CHECK_EQ(m.mask(0), b::A | b::Up);
    m.pad(0, PadButton::South, true);
    CHECK_EQ(m.mask(0), b::A | b::B | b::Up);
    m.pad(0, PadButton::Back, true);
    m.pad(0, PadButton::Start, true);
    CHECK_EQ(m.mask(0), b::A | b::B | b::Up | b::Select | b::Start);
    CHECK_EQ(m.mask(1), 0);
    m.pad(1, PadButton::West, true);  // pad 1 -> port 2
    CHECK_EQ(m.mask(1), b::B);
    m.pad(1, PadButton::North, true);
    CHECK_EQ(m.mask(1), b::A | b::B);
  }
  {
    InputMapper m;  // pad 0 and the keyboard are merged on port 0
    m.key(Key::X, true);
    m.pad(0, PadButton::South, true);
    CHECK_EQ(m.mask(0), b::A | b::B);
  }
  {
    InputMapper m;  // unplugging releases everything that pad held
    m.pad(1, PadButton::East, true);
    m.pad(1, PadButton::DpadLeft, true);
    m.clear_pad(1);
    CHECK_EQ(m.mask(1), 0);
    m.pad(9, PadButton::East, true);   // out-of-range slots are ignored, not a crash
    m.pad(-1, PadButton::East, true);
    m.clear_pad(9);
    CHECK_EQ(m.mask(0), 0);
  }
  {
    InputMapper m;  // focus loss
    m.key(Key::X, true);
    m.pad(0, PadButton::DpadUp, true);
    m.clear_all();
    CHECK_EQ(m.mask(0), 0);
  }
  return test_exit_code("input_map_test");
}
