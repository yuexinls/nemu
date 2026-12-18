// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <string>
#include <vector>

#include "common/console.h"
#include "frontend/keys.h"

namespace emu::frontend {

// Maps keyboards and gamepads to the virtual controller's roles (Role in
// common/console.h); a console's DeviceDesc then says which roles drive which
// of its inputs. Nothing here knows any particular console.
//
// Which keys and buttons drive which role is a Bindings table (remappable;
// stored as text in the shell's settings). Default bindings:
//   keyboard (port 0): arrows or WASD = D-pad, X = A, Z = B, V = X, C = Y,
//                      Q = L, E = R, Return = Start, Right Shift = Select
//   gamepad N (port N): buttons by position (South = B, East = A, West = Y,
//                      North = X, as on a Super Nintendo pad), shoulders = L/R,
//                      triggers = L2/R2, stick clicks = L3/R3, Back = Select,
//                      left stick = StickX/Y, right stick = Stick2X/Y
// With no stick deflected, StickX/Y follow the D-pad (full deflection), so an
// analog-only input is still playable from the keyboard.
// Button roles to keyboard keys (port 0) and gamepad buttons (every pad, its
// own port). Triggers count as L2/R2 beyond kTriggerThreshold, whatever the table.
struct Bindings {
  static constexpr size_t kRoles = static_cast<size_t>(Role::Count_);
  std::array<std::vector<Key>, kRoles> keys{};
  std::array<std::vector<PadButton>, kRoles> buttons{};

  static Bindings defaults();
  // "Up=Up,W|DpadUp;A=X|East;..." - every button role, in Role order. Parsing
  // starts from the defaults: a role that is missing keeps its default, an
  // unknown name is skipped (so files from other versions still load).
  std::string to_text() const;
  static Bindings from_text(const std::string& text);
  bool operator==(const Bindings&) const = default;
};

const char* role_id(Role r);              // "Select"
const char* role_label(Role r);           // "Select", "L2", "Stick X"...
Role role_from_id(const std::string& id);  // Role::None if none
constexpr bool is_button_role(Role r) { return r > Role::None && r < Role::StickX; }

class InputMapper {
 public:
  InputMapper() : bindings_(Bindings::defaults()) {}
  void set_bindings(const Bindings& b) { bindings_ = b; }
  const Bindings& bindings() const { return bindings_; }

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
  Bindings bindings_;

  std::array<bool, static_cast<size_t>(Key::Count_)> keys_{};
  std::array<std::array<bool, static_cast<size_t>(PadButton::Count_)>, kMaxPads> pads_{};
  std::array<std::array<int, static_cast<size_t>(PadAxis::Count_)>, kMaxPads> axes_{};
};

}  // namespace emu::frontend
