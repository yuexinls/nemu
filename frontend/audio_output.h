// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Where a frontend's sound goes. Implementations: the SDL audio queue
// (frontend/sdl/sdl_audio.h), test fakes. In threaded mode these are called
// from the emulation thread too, so they must be thread-safe (SDL's are).
#include <cstddef>

#include "common/types.h"

namespace emu::frontend {

class AudioOutput {
 public:
  virtual ~AudioOutput() = default;
  // Opens the output for 16-bit interleaved stereo at `rate` Hz (reopening if
  // it is already open); false if there is no usable audio device.
  virtual bool open_audio(int rate) {
    (void)rate;
    return false;
  }
  virtual void queue_audio(const s16* frames, size_t count) { (void)frames, (void)count; }
  virtual size_t audio_queued() { return 0; }  // stereo frames not yet played
  virtual void clear_audio() {}
};

}  // namespace emu::frontend
