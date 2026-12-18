// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Gamepads through SDL's game controller API, with no window: up to four pads
// in the order they were connected, translated into the frontend's pad events
// (buttons by position, raw axes, and the left stick doubling as a D-pad).
// Used by both the SDL program and the Qt shell.
#include <array>
#include <deque>

#include "frontend/platform.h"

struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;
union SDL_Event;

namespace emu::frontend {

class SdlGamepads {
 public:
  static constexpr int kMaxPads = 4;

  // Starts SDL's game controller support; without it (no SDL, a failure)
  // available() is false and nothing ever arrives.
  SdlGamepads();
  ~SdlGamepads();
  SdlGamepads(const SdlGamepads&) = delete;
  SdlGamepads& operator=(const SdlGamepads&) = delete;

  bool available() const { return initialized_; }
  // For a program with no SDL window (the Qt shell): pumps SDL's event queue
  // and appends the pad events to `out`.
  void poll(std::deque<Event>& out);
  // For a program that pumps SDL's queue itself: translates one SDL event.
  // Returns false if it was not a gamepad event.
  bool translate(const SDL_Event& e, std::deque<Event>& out);

 private:
  struct Stick {
    bool left = false, right = false, up = false, down = false;
  };
  void open_pad(int device_index, std::deque<Event>& out);
  void close_pad(int instance_id, std::deque<Event>& out);
  int slot_for_instance(int instance_id) const;
  void stick_axis(int slot, int axis, int value, std::deque<Event>& out);

  bool initialized_ = false;
  std::array<SDL_GameController*, kMaxPads> pads_{};
  std::array<int, kMaxPads> pad_ids_{};
  std::array<Stick, kMaxPads> sticks_{};
};

}  // namespace emu::frontend
