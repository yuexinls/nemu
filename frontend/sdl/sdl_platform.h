// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The only file that knows about SDL: a thin translation layer from SDL's
// windows, events and clock to the frontend's Platform interface. It contains
// no emulator logic; everything testable lives in frontend/*.cpp.
#include <array>
#include <deque>
#include <stdexcept>

#include "frontend/platform.h"

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;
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
  static constexpr int kMaxPads = 4;
  struct Stick {
    bool left = false, right = false, up = false, down = false;
  };

  void translate(const SDL_Event& e);
  void open_pad(int device_index);
  void close_pad(int instance_id);
  int slot_for_instance(int instance_id) const;
  void stick_axis(int slot, int axis, int value);
  void queue(Event::Type type, int slot, PadButton button);

  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  SDL_Texture* texture_ = nullptr;
  int texture_w_ = 0, texture_h_ = 0;
  int logical_w_ = 256, logical_h_ = 240;
  u64 frequency_ = 1;
  u32 audio_device_ = 0;  // SDL_AudioDeviceID; 0 = no sound

  std::deque<Event> pending_;
  std::array<SDL_GameController*, kMaxPads> pads_{};
  std::array<int, kMaxPads> pad_ids_{};
  std::array<Stick, kMaxPads> sticks_{};
};

}  // namespace emu::frontend
