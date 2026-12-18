// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/input_map.h"

#include <algorithm>

namespace emu::frontend {

namespace {

constexpr std::array<const char*, static_cast<size_t>(Role::Count_)> kRoleIds = {
    "None", "Up", "Down", "Left", "Right", "A", "B", "X", "Y", "L", "R", "L2", "R2", "L3", "R3",
    "Start", "Select", "StickX", "StickY", "Stick2X", "Stick2Y"};
constexpr std::array<const char*, static_cast<size_t>(Role::Count_)> kRoleLabels = {
    "None", "Up", "Down", "Left", "Right", "A", "B", "X", "Y", "L", "R", "L2", "R2", "L3", "R3",
    "Start", "Select", "Stick X", "Stick Y", "Right stick X", "Right stick Y"};

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= s.size(); ++i)
    if (i == s.size() || s[i] == sep) {
      out.push_back(s.substr(start, i - start));
      start = i + 1;
    }
  return out;
}

}  // namespace

const char* role_id(Role r) {
  const auto i = static_cast<size_t>(r);
  return i < kRoleIds.size() ? kRoleIds[i] : kRoleIds[0];
}

const char* role_label(Role r) {
  const auto i = static_cast<size_t>(r);
  return i < kRoleLabels.size() ? kRoleLabels[i] : kRoleLabels[0];
}

Role role_from_id(const std::string& id) {
  for (size_t i = 1; i < kRoleIds.size(); ++i)
    if (id == kRoleIds[i]) return static_cast<Role>(i);
  return Role::None;
}

Bindings Bindings::defaults() {
  Bindings b;
  auto set = [&](Role r, std::vector<Key> keys, std::vector<PadButton> buttons) {
    b.keys[static_cast<size_t>(r)] = std::move(keys);
    b.buttons[static_cast<size_t>(r)] = std::move(buttons);
  };
  set(Role::Up, {Key::Up, Key::W}, {PadButton::DpadUp});
  set(Role::Down, {Key::Down, Key::S}, {PadButton::DpadDown});
  set(Role::Left, {Key::Left, Key::A}, {PadButton::DpadLeft});
  set(Role::Right, {Key::Right, Key::D}, {PadButton::DpadRight});
  set(Role::A, {Key::X}, {PadButton::East});
  set(Role::B, {Key::Z}, {PadButton::South});
  set(Role::X, {Key::V}, {PadButton::North});
  set(Role::Y, {Key::C}, {PadButton::West});
  set(Role::L, {Key::Q}, {PadButton::LeftShoulder});
  set(Role::R, {Key::E}, {PadButton::RightShoulder});
  set(Role::L3, {}, {PadButton::LeftStick});
  set(Role::R3, {}, {PadButton::RightStick});
  set(Role::Start, {Key::Return}, {PadButton::Start});
  set(Role::Select, {Key::RShift}, {PadButton::Back});
  return b;
}

std::string Bindings::to_text() const {
  std::string out;
  for (size_t r = 1; r < kRoles; ++r) {
    if (!is_button_role(static_cast<Role>(r))) continue;
    if (!out.empty()) out += ';';
    out += role_id(static_cast<Role>(r));
    out += '=';
    for (size_t i = 0; i < keys[r].size(); ++i) out += (i ? "," : "") + std::string(key_id(keys[r][i]));
    out += '|';
    for (size_t i = 0; i < buttons[r].size(); ++i) out += (i ? "," : "") + std::string(pad_button_id(buttons[r][i]));
  }
  return out;
}

Bindings Bindings::from_text(const std::string& text) {
  Bindings b = defaults();
  for (const std::string& entry : split(text, ';')) {
    const size_t eq = entry.find('=');
    if (eq == std::string::npos) continue;
    const Role role = role_from_id(entry.substr(0, eq));
    if (!is_button_role(role)) continue;
    const std::string rest = entry.substr(eq + 1);
    const size_t bar = rest.find('|');
    const auto r = static_cast<size_t>(role);
    b.keys[r].clear();
    b.buttons[r].clear();
    for (const std::string& id : split(rest.substr(0, bar), ','))
      if (const Key k = key_from_id(id); k != Key::Unknown) b.keys[r].push_back(k);
    if (bar != std::string::npos)
      for (const std::string& id : split(rest.substr(bar + 1), ','))
        if (const PadButton p = pad_button_from_id(id); p != PadButton::Unknown) b.buttons[r].push_back(p);
  }
  return b;
}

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
  const auto role = static_cast<size_t>(r);
  if (port == 0)
    for (Key k : bindings_.keys[role])
      if (keys_[static_cast<size_t>(k)]) return true;
  if (port < 0 || port >= kMaxPads) return false;
  const auto& p = pads_[static_cast<size_t>(port)];
  for (PadButton b : bindings_.buttons[role])
    if (p[static_cast<size_t>(b)]) return true;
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
