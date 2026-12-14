// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Everything the App needs from the outside world. The SDL implementation is a
// thin shell around these calls; tests use a scripted fake.
#include <cstddef>
#include <string>

#include "common/console.h"
#include "common/types.h"
#include "frontend/keys.h"

namespace emu::frontend {

struct Event {
  enum class Type { Quit, KeyDown, KeyUp, PadDown, PadUp, PadAxis, PadAdded, PadRemoved, DropFile, FocusLost };
  Type type = Type::Quit;
  Key key = Key::Unknown;                // KeyDown / KeyUp
  PadButton button = PadButton::Unknown; // PadDown / PadUp
  PadAxis axis = PadAxis::LeftX;         // PadAxis
  int value = 0;                         // PadAxis: -32768 .. 32767 (triggers 0 .. 32767)
  int pad = 0;                           // pad slot (0-based) for Pad* events
  std::string path;                      // DropFile
};

class Platform {
 public:
  virtual ~Platform() = default;

  virtual bool poll_event(Event& out) = 0;  // false when the queue is empty
  // Shows a frame: frame.width x frame.height pixels (rows frame.pitch apart),
  // scaled to the shape of frame.display_width x frame.display_height.
  virtual void present(const VideoFrame& frame) = 0;
  virtual u64 now_ns() = 0;                 // monotonic clock
  virtual void sleep_ns(u64 ns) = 0;        // returns after (about) `ns`
  virtual void set_title(const std::string& title) = 0;
  virtual void toggle_fullscreen() = 0;
  virtual void show_error(const std::string& message) = 0;

  // ---- sound (optional: the defaults are a platform without any) ----
  // In threaded mode queue_audio/audio_queued/clear_audio are called from the
  // emulation thread too, so they must be thread-safe (SDL's queue API is).
  // Opens the output for 16-bit interleaved stereo at `rate` Hz; false if there
  // is no usable audio device (the App then simply stays silent).
  virtual bool open_audio(int rate) {
    (void)rate;
    return false;
  }
  virtual void queue_audio(const s16* frames, size_t count) { (void)frames, (void)count; }
  virtual size_t audio_queued() { return 0; }  // stereo frames not yet played
  virtual void clear_audio() {}
};

}  // namespace emu::frontend
