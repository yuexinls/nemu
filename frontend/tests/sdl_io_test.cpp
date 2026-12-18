// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// SdlAudio and SdlGamepads against the real SDL, with its dummy drivers (no
// sound card or display needed). Built only with the SDL frontend.
#include <cstdlib>
#include <vector>

#include "frontend/sdl/sdl_audio.h"
#include "frontend/sdl/sdl_gamepads.h"
#include "common/tests/test_util.h"
#include <deque>

using namespace emu::frontend;

int main() {
#ifdef _WIN32
  _putenv_s("SDL_AUDIODRIVER", "dummy");
#else
  setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif
  {
    SdlGamepads pads;  // before the audio: the two must not tear down each other's SDL
    CHECK(pads.available());
    std::deque<Event> events;
    pads.poll(events);
    for (const Event& e : events) CHECK(e.type != Event::Type::PadDown);  // no pads on a build machine

    SdlAudio audio;
    CHECK_EQ(audio.audio_queued(), size_t{0});  // closed: no sound, no crash
    audio.queue_audio(nullptr, 0);
    CHECK(audio.open_audio(48000));
    std::vector<emu::s16> buf(2 * 4800, 100);
    audio.queue_audio(buf.data(), 4800);
    CHECK(audio.audio_queued() > 0 && audio.audio_queued() <= 4800);
    audio.clear_audio();
    CHECK_EQ(audio.audio_queued(), size_t{0});
    CHECK(audio.open_audio(44100));  // another core's rate: reopened
    audio.queue_audio(buf.data(), 100);
    CHECK(audio.audio_queued() <= 100);
  }
  {
    SdlAudio again;  // SDL comes back up after everything was shut down
    CHECK(again.open_audio(48000));
  }
  return test_exit_code("sdl_io_test");
}
