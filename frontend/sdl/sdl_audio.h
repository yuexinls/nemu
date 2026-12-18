// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Sound through SDL, with no window: SDL's queue API, played on SDL's own
// audio thread. Used by both the SDL program and the Qt shell.
#include "frontend/audio_output.h"

namespace emu::frontend {

class SdlAudio final : public AudioOutput {
 public:
  SdlAudio() = default;
  ~SdlAudio() override;
  SdlAudio(const SdlAudio&) = delete;
  SdlAudio& operator=(const SdlAudio&) = delete;

  bool open_audio(int rate) override;
  void queue_audio(const s16* frames, size_t count) override;
  size_t audio_queued() override;
  void clear_audio() override;

 private:
  void close();
  u32 device_ = 0;  // SDL_AudioDeviceID; 0 = no sound
  bool initialized_ = false;
};

}  // namespace emu::frontend
