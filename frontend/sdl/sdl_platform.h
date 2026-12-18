// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The SDL program's window: a thin translation layer from SDL's window,
// keyboard, events and clock to the frontend's Platform interface; sound and
// gamepads are SdlAudio and SdlGamepads, shared with the Qt shell. It contains
// no emulator logic; everything testable lives in frontend/*.cpp.
#include <deque>
#include <memory>
#include <stdexcept>

#include "frontend/platform.h"
#include "frontend/sdl/sdl_audio.h"
#include "frontend/sdl/sdl_gamepads.h"

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
union SDL_Event;

namespace emu::frontend {

class SdlPlatform final : public Platform {
 public:
  struct Config {
    int scale = 3;               // initial window = scale x 256x240
    bool fullscreen = false;
    bool integer_scale = true;   // pixel-perfect scaling (black borders) vs. stretch to fit
  };

  // Throws std::runtime_error if SDL or the window cannot be created.
  explicit SdlPlatform(const Config& config);
  ~SdlPlatform() override;
  SdlPlatform(const SdlPlatform&) = delete;
  SdlPlatform& operator=(const SdlPlatform&) = delete;

  bool poll_event(Event& out) override;
  void present(const VideoFrame& frame) override;
  u64 now_ns() override;
  void sleep_ns(u64 ns) override;
  void set_title(const std::string& title) override;
  void toggle_fullscreen() override;
  void show_error(const std::string& message) override;
  bool open_audio(int rate) override;
  void queue_audio(const s16* frames, size_t count) override;
  size_t audio_queued() override;
  void clear_audio() override;

 private:
  void translate(const SDL_Event& e);

  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  SDL_Texture* texture_ = nullptr;
  int texture_w_ = 0, texture_h_ = 0;
  int logical_w_ = 256, logical_h_ = 240;
  u64 frequency_ = 1;

  std::deque<Event> pending_;
  std::unique_ptr<SdlAudio> audio_;
  std::unique_ptr<SdlGamepads> pads_;
};

}  // namespace emu::frontend
