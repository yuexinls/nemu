// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/input_map.h"

#include <algorithm>

namespace emu::frontend {

namespace {

Role key_role(Key k) {
  switch (k) {
    case Key::Up: case Key::W: return Role::Up;
    case Key::Down: case Key::S: return Role::Down;
    case Key::Left: case Key::A: return Role::Left;
    case Key::Right: case Key::D: return Role::Right;
    case Key::X: return Role::A;
    case Key::Z: return Role::B;
    case Key::V: return Role::X;
    case Key::C: return Role::Y;
    case Key::Q: return Role::L;
    case Key::E: return Role::R;
    case Key::Return: return Role::Start;
    case Key::RShift: return Role::Select;
    default: return Role::None;
  }
}

Role pad_role(PadButton b) {
  switch (b) {
    case PadButton::DpadUp: return Role::Up;
    case PadButton::DpadDown: return Role::Down;
    case PadButton::DpadLeft: return Role::Left;
    case PadButton::DpadRight: return Role::Right;
    case PadButton::South: return Role::B;
    case PadButton::East: return Role::A;
    case PadButton::West: return Role::Y;
    case PadButton::North: return Role::X;
    case PadButton::LeftShoulder: return Role::L;
    case PadButton::RightShoulder: return Role::R;
    case PadButton::LeftStick: return Role::L3;
    case PadButton::RightStick: return Role::R3;
    case PadButton::Back: return Role::Select;
    case PadButton::Start: return Role::Start;
    default: return Role::None;
  }
}

}  // namespace

void InputMapper::key(Key k, bool down) { keys_[static_cast<size_t>(k)] = down; }

void InputMapper::pad(int slot, PadButton b, bool down) {
  if (slot < 0 || slot >= kMaxPads) return;
  pads_[static_cast<size_t>(slot)][static_cast<size_t>(b)] = down;
}

void InputMapper::axis(int slot, PadAxis a, int value) {
  if (slot < 0 || slot >= kMaxPads || a == PadAxis::Count_) return;
  axes_[static_cast<size_t>(slot)][static_cast<size_t>(a)] = std::clamp(value, -32768, 32767);
}

void InputMapper::clear_pad(int slot) {
  if (slot < 0 || slot >= kMaxPads) return;
  pads_[static_cast<size_t>(slot)].fill(false);
  axes_[static_cast<size_t>(slot)].fill(0);
}

void InputMapper::clear_all() {
  keys_.fill(false);
  for (auto& p : pads_) p.fill(false);
  for (auto& a : axes_) a.fill(0);
}

bool InputMapper::raw(int port, Role r) const {
  if (r == Role::None || is_axis(r)) return false;
  if (port == 0)
    for (size_t k = 0; k < keys_.size(); ++k)
      if (keys_[k] && key_role(static_cast<Key>(k)) == r) return true;
  if (port < 0 || port >= kMaxPads) return false;
  const auto& p = pads_[static_cast<size_t>(port)];
  for (size_t b = 0; b < p.size(); ++b)
    if (p[b] && pad_role(static_cast<PadButton>(b)) == r) return true;
  const auto& ax = axes_[static_cast<size_t>(port)];
  if (r == Role::L2) return ax[static_cast<size_t>(PadAxis::TriggerLeft)] > kTriggerThreshold;
  if (r == Role::R2) return ax[static_cast<size_t>(PadAxis::TriggerRight)] > kTriggerThreshold;
  return false;
}

bool InputMapper::held(int port, Role r) const {
  if (!raw(port, r)) return false;
  switch (r) {
    case Role::Up: return !raw(port, Role::Down);
    case Role::Down: return !raw(port, Role::Up);
    case Role::Left: return !raw(port, Role::Right);
    case Role::Right: return !raw(port, Role::Left);
    default: return true;
  }
}

s16 InputMapper::axis_value(int port, Role r) const {
  if (port < 0 || port >= kMaxPads) return 0;
  const auto& ax = axes_[static_cast<size_t>(port)];
  auto get = [&](PadAxis a) { return static_cast<s16>(ax[static_cast<size_t>(a)]); };
  switch (r) {
    case Role::StickX:
    case Role::StickY: {
      const s16 x = get(PadAxis::LeftX), y = get(PadAxis::LeftY);
      if (x != 0 || y != 0) return r == Role::StickX ? x : y;
      // No stick input: the D-pad (or keys) at full deflection.
      if (r == Role::StickX) return held(port, Role::Left) ? s16{-32767} : held(port, Role::Right) ? s16{32767} : s16{0};
      return held(port, Role::Up) ? s16{-32767} : held(port, Role::Down) ? s16{32767} : s16{0};
    }
    case Role::Stick2X: return get(PadAxis::RightX);
    case Role::Stick2Y: return get(PadAxis::RightY);
    default: return 0;
  }
}

InputState InputMapper::state(int port, const DeviceDesc& device) const {
  InputState s;
  const size_t n = std::min(device.inputs.size(), static_cast<size_t>(InputState::kMax));
  for (size_t i = 0; i < n; ++i) {
    const InputDesc& in = device.inputs[i];
    if (in.axis) {
      for (Role r : in.roles)
        if (is_axis(r)) {
          s.values[i] = axis_value(port, r);
          break;
        }
    } else {
      for (Role r : in.roles)
        if (held(port, r)) {
          s.values[i] = 1;
          break;
        }
    }
  }
  return s;
}

}  // namespace emu::frontend
