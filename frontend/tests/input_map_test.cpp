// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/tests/test_util.h"
#include "frontend/input_map.h"
#include "nes/core/nes.h"

using namespace emu;
using namespace emu::frontend;
namespace b = emu::nes::button;

namespace {

// The NES controller's bits, as the console sees them through its own
// description of the pad: the role mapping end to end.
u32 nes_mask(const InputMapper& m, int port) {
  static const DeviceDesc pad = nes::Nes().ports()[0].devices[0];
  const InputState s = m.state(port, pad);
  u32 mask = 0;
  for (int i = 0; i < 8; ++i)
    if (s.button(i)) mask |= 1u << i;
  return mask;
}

}  // namespace

int main(int, char**) {
  // --- keyboard bindings ---
  {
    InputMapper m;
    CHECK_EQ(nes_mask(m, 0), 0);
    m.key(Key::X, true);
    CHECK_EQ(nes_mask(m, 0), b::A);
    m.key(Key::Z, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::B);
    m.key(Key::Return, true);
    m.key(Key::RShift, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::B | b::Start | b::Select);
    m.key(Key::X, false);
    CHECK_EQ(nes_mask(m, 0), b::B | b::Start | b::Select);
    CHECK_EQ(nes_mask(m, 1), 0);  // the keyboard only drives port 0
  }
  {
    InputMapper m;
    m.key(Key::Escape, true);  // hotkeys and unknown keys are not buttons
    m.key(Key::F5, true);
    m.key(Key::Unknown, true);
    CHECK_EQ(nes_mask(m, 0), 0);
  }

  // --- arrows and WASD are interchangeable, and holding either counts ---
  {
    InputMapper m;
    m.key(Key::Up, true);
    m.key(Key::W, true);
    CHECK_EQ(nes_mask(m, 0), b::Up);
    m.key(Key::Up, false);
    CHECK_EQ(nes_mask(m, 0), b::Up);  // W is still down
    m.key(Key::W, false);
    CHECK_EQ(nes_mask(m, 0), 0);
    m.key(Key::A, true);
    m.key(Key::S, true);
    CHECK_EQ(nes_mask(m, 0), b::Left | b::Down);
  }

  // --- opposite directions cancel (a real D-pad cannot do both) ---
  {
    InputMapper m;
    m.key(Key::Up, true);
    m.key(Key::Down, true);
    m.key(Key::X, true);
    CHECK_EQ(nes_mask(m, 0), b::A);
    CHECK(!m.held(0, Role::Up) && !m.held(0, Role::Down));
  }
  {
    InputMapper m;
    m.key(Key::Left, true);
    m.key(Key::Right, true);
    CHECK_EQ(nes_mask(m, 0), 0);
    m.key(Key::Right, false);  // releasing one restores the other
    CHECK_EQ(nes_mask(m, 0), b::Left);
  }
  {
    InputMapper m;  // the cancel also applies across sources: keyboard Left + pad Right
    m.key(Key::Left, true);
    m.pad(0, PadButton::DpadRight, true);
    CHECK_EQ(nes_mask(m, 0), 0);
  }

  // --- gamepads ---
  {
    InputMapper m;
    m.pad(0, PadButton::East, true);
    m.pad(0, PadButton::DpadUp, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::Up);
    m.pad(0, PadButton::South, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::B | b::Up);
    m.pad(0, PadButton::Back, true);
    m.pad(0, PadButton::Start, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::B | b::Up | b::Select | b::Start);
    CHECK_EQ(nes_mask(m, 1), 0);
    m.pad(1, PadButton::West, true);  // pad 1 -> port 2
    CHECK_EQ(nes_mask(m, 1), b::B);
    m.pad(1, PadButton::North, true);
    CHECK_EQ(nes_mask(m, 1), b::A | b::B);
  }
  {
    InputMapper m;  // pad 0 and the keyboard are merged on port 0
    m.key(Key::X, true);
    m.pad(0, PadButton::South, true);
    CHECK_EQ(nes_mask(m, 0), b::A | b::B);
  }
  {
    InputMapper m;  // unplugging releases everything that pad held
    m.pad(1, PadButton::East, true);
    m.pad(1, PadButton::DpadLeft, true);
    m.clear_pad(1);
    CHECK_EQ(nes_mask(m, 1), 0);
    m.pad(9, PadButton::East, true);   // out-of-range slots are ignored, not a crash
    m.pad(-1, PadButton::East, true);
    m.clear_pad(9);
    CHECK_EQ(nes_mask(m, 0), 0);
  }
  {
    InputMapper m;  // focus loss
    m.key(Key::X, true);
    m.pad(0, PadButton::DpadUp, true);
    m.clear_all();
    CHECK_EQ(nes_mask(m, 0), 0);
  }
  // --- the rest of the virtual controller: X/Y/L/R, shoulders, sticks, triggers ---
  {
    InputMapper m;
    m.key(Key::V, true);
    m.key(Key::C, true);
    m.key(Key::Q, true);
    m.key(Key::E, true);
    CHECK(m.held(0, Role::X) && m.held(0, Role::Y) && m.held(0, Role::L) && m.held(0, Role::R));
    CHECK_EQ(nes_mask(m, 0), b::A | b::B);  // the NES pad takes X and Y as A and B
    CHECK(!m.held(1, Role::X));
  }
  {
    InputMapper m;
    m.pad(2, PadButton::LeftShoulder, true);
    m.pad(2, PadButton::RightStick, true);
    CHECK(m.held(2, Role::L) && m.held(2, Role::R3) && !m.held(2, Role::R));
    m.axis(2, PadAxis::TriggerRight, InputMapper::kTriggerThreshold);
    CHECK(!m.held(2, Role::R2));               // at the threshold: not yet
    m.axis(2, PadAxis::TriggerRight, InputMapper::kTriggerThreshold + 1);
    CHECK(m.held(2, Role::R2));
    m.axis(2, PadAxis::LeftX, -20000);
    m.axis(2, PadAxis::RightY, 40000);         // clamped
    CHECK_EQ(m.axis_value(2, Role::StickX), -20000);
    CHECK_EQ(m.axis_value(2, Role::StickY), 0);  // the stick is deflected: no D-pad stand-in
    CHECK_EQ(m.axis_value(2, Role::Stick2Y), 32767);
    m.clear_pad(2);                            // unplugging centres the sticks too
    CHECK_EQ(m.axis_value(2, Role::StickX), 0);
    CHECK(!m.held(2, Role::R2));
    m.axis(7, PadAxis::LeftX, 100);            // out-of-range slot: ignored
    m.axis(0, PadAxis::Count_, 100);
    CHECK_EQ(m.axis_value(7, Role::StickX), 0);
  }
  {
    InputMapper m;  // with the stick centred, the D-pad stands in for it at full deflection
    m.key(Key::Left, true);
    m.key(Key::Down, true);
    CHECK_EQ(m.axis_value(0, Role::StickX), -32767);
    CHECK_EQ(m.axis_value(0, Role::StickY), 32767);
    m.key(Key::Right, true);                   // Left + Right cancel: centred
    CHECK_EQ(m.axis_value(0, Role::StickX), 0);
  }
  {
    // An analog device: each input takes its first role of the right kind.
    const DeviceDesc analog{"t", "Analog pad",
                            {{"Fire", false, {Role::A}},
                             {"X axis", true, {Role::StickX}},
                             {"Y axis", true, {Role::StickY}},
                             {"Throttle", true, {Role::Stick2Y}},
                             {"Odd", true, {Role::A, Role::Stick2X}}}};
    InputMapper m;
    m.pad(0, PadButton::East, true);
    m.axis(0, PadAxis::LeftX, 1234);
    m.axis(0, PadAxis::LeftY, -4321);
    m.axis(0, PadAxis::RightY, 777);
    m.axis(0, PadAxis::RightX, -5);
    const InputState s = m.state(0, analog);
    CHECK_EQ(s.values[0], 1);
    CHECK_EQ(s.values[1], 1234);
    CHECK_EQ(s.values[2], -4321);
    CHECK_EQ(s.values[3], 777);
    CHECK_EQ(s.values[4], -5);                 // a button role on an axis input is skipped
    CHECK_EQ(s.values[5], 0);
  }
  {  // remapping: a binding table replaces the defaults
    InputMapper m;
    Bindings b = Bindings::defaults();
    b.keys[size_t(Role::A)] = {Key::Space, Key::K};
    b.buttons[size_t(Role::A)] = {PadButton::West};
    b.keys[size_t(Role::B)].clear();
    m.set_bindings(b);
    m.key(Key::X, true);  // no longer A
    CHECK(!m.held(0, Role::A));
    m.key(Key::K, true);
    CHECK(m.held(0, Role::A));
    m.key(Key::K, false);
    m.key(Key::Space, true);
    CHECK(m.held(0, Role::A));
    m.key(Key::Z, true);  // B unbound on the keyboard
    CHECK(!m.held(0, Role::B));
    m.pad(1, PadButton::West, true);
    CHECK(m.held(1, Role::A));
    m.pad(1, PadButton::East, true);  // was A: now nothing
    CHECK(m.held(1, Role::A) && !m.held(1, Role::B));
    m.pad(1, PadButton::West, false);
    CHECK(!m.held(1, Role::A));
    m.pad(2, PadButton::South, true);  // B's pad button unchanged
    CHECK(m.held(2, Role::B));
    CHECK(m.bindings() == b);
  }
  {  // text form: round trip, defaults for what is missing, unknown names skipped
    Bindings b = Bindings::defaults();
    b.keys[size_t(Role::Start)] = {Key::Space, Key::KeypadEnter};
    b.buttons[size_t(Role::Select)] = {};
    b.keys[size_t(Role::L2)] = {Key::Num1};
    const std::string text = b.to_text();
    CHECK(text.find("Start=Space,KeypadEnter|Start") != std::string::npos);
    CHECK(text.ends_with("Select=RShift|"));  // the last role: nothing after it
    CHECK(Bindings::from_text(text) == b);
    CHECK(Bindings::from_text("") == Bindings::defaults());
    CHECK(Bindings::from_text(Bindings::defaults().to_text()) == Bindings::defaults());
    const Bindings odd = Bindings::from_text("A=Space,NoSuchKey|Banana,North;Bogus=X|South;StickX=Q|;garbage");
    CHECK(odd.keys[size_t(Role::A)] == std::vector<Key>{Key::Space});
    CHECK(odd.buttons[size_t(Role::A)] == std::vector<PadButton>{PadButton::North});
    CHECK(odd.keys[size_t(Role::B)] == Bindings::defaults().keys[size_t(Role::B)]);  // missing: default
    CHECK(odd.keys[size_t(Role::StickX)].empty());                                     // axes: never bound
    CHECK(Bindings::from_text("A=|").keys[size_t(Role::A)].empty());                    // explicitly nothing
  }
  {  // names: every key and button survives id -> enum; labels exist
    for (int k = 1; k < int(Key::Count_); ++k) {
      CHECK(key_from_id(key_id(Key(k))) == Key(k));
      CHECK(std::string(key_label(Key(k))).size() > 0);
    }
    for (int p = 1; p < int(PadButton::Count_); ++p) CHECK(pad_button_from_id(pad_button_id(PadButton(p))) == PadButton(p));
    CHECK(key_from_id("Nope") == Key::Unknown && pad_button_from_id("") == PadButton::Unknown);
    CHECK(std::string(key_label(Key::RShift)) == "Right Shift" && std::string(key_id(Key::RShift)) == "RShift");
    CHECK(role_from_id("Select") == Role::Select && std::string(role_label(Role::Stick2X)) == "Right stick X");
    CHECK(!is_button_role(Role::None) && is_button_role(Role::Select) && !is_button_role(Role::StickX));
  }
  return test_exit_code("input_map_test");
}
