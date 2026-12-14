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

#include "common/types.h"
#include "frontend/keys.h"

namespace emu::frontend {

struct Event {
  enum class Type { Quit, KeyDown, KeyUp, PadDown, PadUp, PadAdded, PadRemoved, DropFile, FocusLost };
  Type type = Type::Quit;
  Key key = Key::Unknown;                // KeyDown / KeyUp
  PadButton button = PadButton::Unknown; // PadDown / PadUp
  int pad = 0;                           // pad slot (0-based) for Pad* events
  std::string path;                      // DropFile
};

class Platform {
 public:
  virtual ~Platform() = default;

  virtual bool poll_event(Event& out) = 0;  // false when the queue is empty
  // 0x00RRGGBB pixels, row-major, `width` x `height`.
  virtual void present(const u32* pixels, int width, int height) = 0;
  virtual u64 now_ns() = 0;                 // monotonic clock
  virtual void sleep_ns(u64 ns) = 0;        // returns after (about) `ns`
  virtual void set_title(const std::string& title) = 0;
  virtual void toggle_fullscreen() = 0;
  virtual void show_error(const std::string& message) = 0;

  // ---- sound (optional: the defaults are a platform without any) ----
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
