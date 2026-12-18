// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/sdl/sdl_gamepads.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

namespace emu::frontend {

namespace {

PadButton to_pad_button(Uint8 b) {
  switch (b) {
    case SDL_CONTROLLER_BUTTON_A: return PadButton::South;
    case SDL_CONTROLLER_BUTTON_B: return PadButton::East;
    case SDL_CONTROLLER_BUTTON_X: return PadButton::West;
    case SDL_CONTROLLER_BUTTON_Y: return PadButton::North;
    case SDL_CONTROLLER_BUTTON_BACK: return PadButton::Back;
    case SDL_CONTROLLER_BUTTON_START: return PadButton::Start;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PadButton::DpadUp;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PadButton::DpadDown;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PadButton::DpadLeft;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PadButton::DpadRight;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PadButton::LeftShoulder;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PadButton::RightShoulder;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return PadButton::LeftStick;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return PadButton::RightStick;
    default: return PadButton::Unknown;
  }
}

// The left stick doubles as a D-pad, with hysteresis so that it does not chatter
// around the threshold.
constexpr int kStickPress = 16000;
constexpr int kStickRelease = 8000;

Event pad_event(Event::Type type, int slot, PadButton button) {
  Event e;
  e.type = type;
  e.pad = slot;
  e.button = button;
  return e;
}

}  // namespace

SdlGamepads::SdlGamepads() {
  pad_ids_.fill(-1);
  SDL_SetMainReady();
  // Pads keep working while another program's window (or a Qt window, which
  // SDL does not know about) has the focus; the interface decides what to ignore.
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  // Without an SDL window, nobody reads SDL_QUIT: leave Ctrl+C and SIGTERM to
  // the program (SDL would otherwise turn them into an event and swallow them).
  if (!SDL_WasInit(SDL_INIT_VIDEO)) SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  initialized_ = SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) == 0;
}

SdlGamepads::~SdlGamepads() {
  for (SDL_GameController* pad : pads_)
    if (pad) SDL_GameControllerClose(pad);
  if (initialized_) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
}

int SdlGamepads::slot_for_instance(int instance_id) const {
  for (int i = 0; i < kMaxPads; ++i)
    if (pads_[i] && pad_ids_[i] == instance_id) return i;
  return -1;
}

void SdlGamepads::open_pad(int device_index, std::deque<Event>& out) {
  if (!SDL_IsGameController(device_index)) return;
  const int instance_id = static_cast<int>(SDL_JoystickGetDeviceInstanceID(device_index));
  if (slot_for_instance(instance_id) >= 0) return;  // already open
  for (int slot = 0; slot < kMaxPads; ++slot) {
    if (pads_[slot]) continue;
    SDL_GameController* pad = SDL_GameControllerOpen(device_index);
    if (!pad) return;
    pads_[slot] = pad;
    pad_ids_[slot] = instance_id;
    sticks_[slot] = Stick{};
    out.push_back(pad_event(Event::Type::PadAdded, slot, PadButton::Unknown));
    return;
  }
}

void SdlGamepads::close_pad(int instance_id, std::deque<Event>& out) {
  const int slot = slot_for_instance(instance_id);
  if (slot < 0) return;
  SDL_GameControllerClose(pads_[slot]);
  pads_[slot] = nullptr;
  pad_ids_[slot] = -1;
  sticks_[slot] = Stick{};
  out.push_back(pad_event(Event::Type::PadRemoved, slot, PadButton::Unknown));
}

void SdlGamepads::stick_axis(int slot, int axis, int value, std::deque<Event>& out) {
  // Every axis also goes out raw, for analog inputs.
  Event raw;
  raw.type = Event::Type::PadAxis;
  raw.pad = slot;
  raw.value = value;
  switch (axis) {
    case SDL_CONTROLLER_AXIS_LEFTX: raw.axis = PadAxis::LeftX; break;
    case SDL_CONTROLLER_AXIS_LEFTY: raw.axis = PadAxis::LeftY; break;
    case SDL_CONTROLLER_AXIS_RIGHTX: raw.axis = PadAxis::RightX; break;
    case SDL_CONTROLLER_AXIS_RIGHTY: raw.axis = PadAxis::RightY; break;
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: raw.axis = PadAxis::TriggerLeft; break;
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: raw.axis = PadAxis::TriggerRight; break;
    default: raw.axis = PadAxis::Count_; break;
  }
  if (raw.axis != PadAxis::Count_) out.push_back(raw);
  Stick& s = sticks_[slot];
  auto update = [&](bool& state, bool want_press, bool want_release, PadButton button) {
    if (!state && want_press) {
      state = true;
      out.push_back(pad_event(Event::Type::PadDown, slot, button));
    } else if (state && want_release) {
      state = false;
      out.push_back(pad_event(Event::Type::PadUp, slot, button));
    }
  };
  if (axis == SDL_CONTROLLER_AXIS_LEFTX) {
    update(s.left, value < -kStickPress, value > -kStickRelease, PadButton::DpadLeft);
    update(s.right, value > kStickPress, value < kStickRelease, PadButton::DpadRight);
  } else if (axis == SDL_CONTROLLER_AXIS_LEFTY) {  // SDL: up is negative
    update(s.up, value < -kStickPress, value > -kStickRelease, PadButton::DpadUp);
    update(s.down, value > kStickPress, value < kStickRelease, PadButton::DpadDown);
  }
}

bool SdlGamepads::translate(const SDL_Event& e, std::deque<Event>& out) {
  switch (e.type) {
    case SDL_CONTROLLERDEVICEADDED:
      open_pad(e.cdevice.which, out);  // `which` is a device index here
      return true;
    case SDL_CONTROLLERDEVICEREMOVED:
      close_pad(e.cdevice.which, out);  // ... but an instance id here
      return true;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP: {
      const int slot = slot_for_instance(static_cast<int>(e.cbutton.which));
      const PadButton b = to_pad_button(e.cbutton.button);
      if (slot >= 0 && b != PadButton::Unknown)
        out.push_back(pad_event(e.type == SDL_CONTROLLERBUTTONDOWN ? Event::Type::PadDown : Event::Type::PadUp, slot, b));
      return true;
    }
    case SDL_CONTROLLERAXISMOTION: {
      const int slot = slot_for_instance(static_cast<int>(e.caxis.which));
      if (slot >= 0) stick_axis(slot, e.caxis.axis, e.caxis.value, out);
      return true;
    }
    default:
      return false;
  }
}

void SdlGamepads::poll(std::deque<Event>& out) {
  if (!initialized_) return;
  SDL_Event e;
  while (SDL_PollEvent(&e)) translate(e, out);
}

}  // namespace emu::frontend
