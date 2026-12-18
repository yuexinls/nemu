// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/sdl/sdl_audio.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

namespace emu::frontend {

// SDL's queue API: the session pushes finished samples, SDL's audio thread
// plays them. allowed_changes = 0 makes SDL convert if the device wants another
// format or rate, so the session always deals in its own. SDL locks the device
// in each of these calls, so they are safe from the emulation thread.

SdlAudio::~SdlAudio() {
  close();
  if (initialized_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void SdlAudio::close() {
  if (device_) SDL_CloseAudioDevice(device_);
  device_ = 0;
}

bool SdlAudio::open_audio(int rate) {
  close();  // a core with another rate: reopen
  if (!initialized_) {
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return false;
    initialized_ = true;
  }
  SDL_AudioSpec want{};
  want.freq = rate;
  want.format = AUDIO_S16SYS;
  want.channels = 2;
  want.samples = 512;  // device buffer: ~11 ms at 48 kHz
  SDL_AudioSpec have{};
  device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!device_) return false;
  SDL_PauseAudioDevice(device_, 0);
  return true;
}

void SdlAudio::queue_audio(const s16* frames, size_t count) {
  if (device_) SDL_QueueAudio(device_, frames, static_cast<Uint32>(count * 2 * sizeof(s16)));
}

size_t SdlAudio::audio_queued() { return device_ ? SDL_GetQueuedAudioSize(device_) / (2 * sizeof(s16)) : 0; }

void SdlAudio::clear_audio() {
  if (device_) SDL_ClearQueuedAudio(device_);
}

}  // namespace emu::frontend
