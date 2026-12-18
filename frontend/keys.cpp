// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/keys.h"

#include <array>

namespace emu::frontend {

namespace {

#define NUKORA_ID(name, label) #name,
#define NUKORA_LABEL(name, label) label,
constexpr std::array<const char*, static_cast<size_t>(Key::Count_)> kKeyIds = {NUKORA_KEYS(NUKORA_ID)};
constexpr std::array<const char*, static_cast<size_t>(Key::Count_)> kKeyLabels = {NUKORA_KEYS(NUKORA_LABEL)};
constexpr std::array<const char*, static_cast<size_t>(PadButton::Count_)> kPadIds = {NUKORA_PAD_BUTTONS(NUKORA_ID)};
constexpr std::array<const char*, static_cast<size_t>(PadButton::Count_)> kPadLabels = {NUKORA_PAD_BUTTONS(NUKORA_LABEL)};
#undef NUKORA_ID
#undef NUKORA_LABEL

template <typename E, size_t N>
const char* lookup(const std::array<const char*, N>& table, E e) {
  const auto i = static_cast<size_t>(e);
  return i < N ? table[i] : table[0];
}

template <typename E, size_t N>
E find(const std::array<const char*, N>& table, const std::string& id) {
  for (size_t i = 1; i < N; ++i)
    if (id == table[i]) return static_cast<E>(i);
  return static_cast<E>(0);
}

}  // namespace

const char* key_id(Key k) { return lookup(kKeyIds, k); }
const char* key_label(Key k) { return lookup(kKeyLabels, k); }
Key key_from_id(const std::string& id) { return find<Key>(kKeyIds, id); }
const char* pad_button_id(PadButton b) { return lookup(kPadIds, b); }
const char* pad_button_label(PadButton b) { return lookup(kPadLabels, b); }
PadButton pad_button_from_id(const std::string& id) { return find<PadButton>(kPadIds, id); }

const char* pad_button_short(PadButton b) {
  switch (b) {
    case PadButton::DpadUp: return "D-pad \xE2\x86\x91";     // arrows in UTF-8
    case PadButton::DpadDown: return "D-pad \xE2\x86\x93";
    case PadButton::DpadLeft: return "D-pad \xE2\x86\x90";
    case PadButton::DpadRight: return "D-pad \xE2\x86\x92";
    case PadButton::LeftShoulder: return "LB";
    case PadButton::RightShoulder: return "RB";
    case PadButton::LeftStick: return "L3";
    case PadButton::RightStick: return "R3";
    default: return pad_button_id(b);  // South, East, West, North, Back, Start
  }
}

}  // namespace emu::frontend
