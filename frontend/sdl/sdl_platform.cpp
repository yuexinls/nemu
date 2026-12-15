// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/sdl/sdl_platform.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

namespace emu::frontend {

namespace {

Key to_key(SDL_Scancode sc) {
  switch (sc) {
    case SDL_SCANCODE_UP: return Key::Up;
    case SDL_SCANCODE_DOWN: return Key::Down;
    case SDL_SCANCODE_LEFT: return Key::Left;
    case SDL_SCANCODE_RIGHT: return Key::Right;
    case SDL_SCANCODE_W: return Key::W;
    case SDL_SCANCODE_A: return Key::A;
    case SDL_SCANCODE_S: return Key::S;
    case SDL_SCANCODE_D: return Key::D;
    case SDL_SCANCODE_Z: return Key::Z;
    case SDL_SCANCODE_X: return Key::X;
    case SDL_SCANCODE_C: return Key::C;
    case SDL_SCANCODE_V: return Key::V;
    case SDL_SCANCODE_Q: return Key::Q;
    case SDL_SCANCODE_E: return Key::E;
    case SDL_SCANCODE_RETURN: return Key::Return;
    case SDL_SCANCODE_RSHIFT: return Key::RShift;
    case SDL_SCANCODE_ESCAPE: return Key::Escape;
    case SDL_SCANCODE_TAB: return Key::Tab;
    case SDL_SCANCODE_P: return Key::P;
    case SDL_SCANCODE_R: return Key::R;
    case SDL_SCANCODE_M: return Key::M;
    case SDL_SCANCODE_F5: return Key::F5;
    case SDL_SCANCODE_F8: return Key::F8;
    case SDL_SCANCODE_F11: return Key::F11;
    case SDL_SCANCODE_F12: return Key::F12;
    case SDL_SCANCODE_1: return Key::Num1;
    case SDL_SCANCODE_2: return Key::Num2;
    case SDL_SCANCODE_3: return Key::Num3;
    case SDL_SCANCODE_4: return Key::Num4;
    default: return Key::Unknown;
  }
}

}  // namespace

SdlPlatform::SdlPlatform(const Config& config) {
  SDL_SetMainReady();
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) < 0)
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());

  const int scale = config.scale < 1 ? 1 : config.scale;
  window_ = SDL_CreateWindow("Nemu", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 256 * scale, 240 * scale,
                             SDL_WINDOW_RESIZABLE);
  if (!window_) {
    const std::string err = SDL_GetError();
    SDL_Quit();
    throw std::runtime_error("Cannot create the window: " + err);
  }
  SDL_SetWindowMinimumSize(window_, 256, 240);

  SDL_Surface* icon = SDL_LoadBMP("assets/nemu_icon.bmp");
  if (icon) {
    SDL_SetWindowIcon(window_, icon);
    SDL_FreeSurface(icon);
  }

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");  // crisp pixels, no blur
  renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED);
  if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
  if (!renderer_) {
    const std::string err = SDL_GetError();
    SDL_DestroyWindow(window_);
    SDL_Quit();
    throw std::runtime_error("Cannot create a renderer: " + err);
  }
  SDL_RenderSetLogicalSize(renderer_, 256, 240);
  SDL_RenderSetIntegerScale(renderer_, config.integer_scale ? SDL_TRUE : SDL_FALSE);

  frequency_ = SDL_GetPerformanceFrequency();
  audio_ = std::make_unique<SdlAudio>();
  pads_ = std::make_unique<SdlGamepads>();
  if (config.fullscreen) SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
}

SdlPlatform::~SdlPlatform() {
  audio_.reset();
  pads_.reset();
  if (texture_) SDL_DestroyTexture(texture_);
  if (renderer_) SDL_DestroyRenderer(renderer_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
}

// ---- events ---------------------------------------------------------------

void SdlPlatform::translate(const SDL_Event& e) {
  switch (e.type) {
    case SDL_QUIT: {
      Event ev;
      ev.type = Event::Type::Quit;
      pending_.push_back(ev);
      break;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      if (e.key.repeat) break;  // auto-repeat must not re-trigger hotkeys
      const Key k = to_key(e.key.keysym.scancode);
      if (k == Key::Unknown) break;
      Event ev;
      ev.type = e.type == SDL_KEYDOWN ? Event::Type::KeyDown : Event::Type::KeyUp;
      ev.key = k;
      pending_.push_back(ev);
      break;
    }
    case SDL_WINDOWEVENT:
      if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        Event ev;
        ev.type = Event::Type::FocusLost;
        pending_.push_back(ev);
      }
      break;
    case SDL_DROPFILE: {
      Event ev;
      ev.type = Event::Type::DropFile;
      ev.path = e.drop.file;
      SDL_free(e.drop.file);
      pending_.push_back(ev);
      break;
    }
    default:
      pads_->translate(e, pending_);
      break;
  }
}

bool SdlPlatform::poll_event(Event& out) {
  for (;;) {
    if (!pending_.empty()) {
      out = pending_.front();
      pending_.pop_front();
      return true;
    }
    SDL_Event e;
    if (!SDL_PollEvent(&e)) return false;
    translate(e);
  }
}

// ---- output and time ------------------------------------------------------

void SdlPlatform::present(const VideoFrame& f) {
  const int width = f.width, height = f.height;
  if (!texture_ || texture_w_ != width || texture_h_ != height) {
    if (texture_) SDL_DestroyTexture(texture_);
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, width, height);
    texture_w_ = width;
    texture_h_ = height;
    if (!texture_) return;
  }
  // The logical size is the frame's display size: a core that doubles its
  // resolution mid-game keeps the same picture size on screen.
  const int dw = f.display_width > 0 ? f.display_width : width;
  const int dh = f.display_height > 0 ? f.display_height : height;
  if (dw != logical_w_ || dh != logical_h_) {
    SDL_RenderSetLogicalSize(renderer_, dw, dh);
    logical_w_ = dw;
    logical_h_ = dh;
  }
  const int pitch = f.pitch > 0 ? f.pitch : width;
  SDL_UpdateTexture(texture_, nullptr, f.pixels, pitch * static_cast<int>(sizeof(u32)));
  SDL_RenderClear(renderer_);
  SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
  SDL_RenderPresent(renderer_);
}

u64 SdlPlatform::now_ns() {
  const u64 c = SDL_GetPerformanceCounter();
  return (c / frequency_) * 1000000000ull + (c % frequency_) * 1000000000ull / frequency_;
}

// SDL_Delay is only millisecond-accurate (and may oversleep), so sleep coarsely
// and spin for the last stretch.
void SdlPlatform::sleep_ns(u64 ns) {
  const u64 target = now_ns() + ns;
  if (ns > 2'000'000) SDL_Delay(static_cast<Uint32>((ns - 1'500'000) / 1'000'000));
  while (now_ns() < target) {
  }
}

void SdlPlatform::set_title(const std::string& title) { SDL_SetWindowTitle(window_, title.c_str()); }

void SdlPlatform::toggle_fullscreen() {
  const bool full = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
  SDL_SetWindowFullscreen(window_, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

void SdlPlatform::show_error(const std::string& message) {
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Nemu", message.c_str(), window_);
}

// ---- sound -----------------------------------------------------------------

bool SdlPlatform::open_audio(int rate) { return audio_->open_audio(rate); }
void SdlPlatform::queue_audio(const s16* frames, size_t count) { audio_->queue_audio(frames, count); }
size_t SdlPlatform::audio_queued() { return audio_->audio_queued(); }
void SdlPlatform::clear_audio() { audio_->clear_audio(); }

}  // namespace emu::frontend
