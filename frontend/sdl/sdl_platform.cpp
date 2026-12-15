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

// SDL scan codes are USB HID usage ids (fixed numbers), so one table covers
// every key: physical keys, as on a US layout.
static_assert(int(Key::Z) - int(Key::A) == 25 && int(Key::Num9) - int(Key::Num1) == 8 &&
              int(Key::F12) - int(Key::F1) == 11 && int(Key::Keypad9) - int(Key::Keypad1) == 8,
              "to_key() counts on these runs of keys being contiguous");

Key to_key(SDL_Scancode sc) {
  const int c = static_cast<int>(sc);
  if (c >= 4 && c <= 29) return static_cast<Key>(static_cast<int>(Key::A) + (c - 4));         // A..Z
  if (c >= 30 && c <= 38) return static_cast<Key>(static_cast<int>(Key::Num1) + (c - 30));   // 1..9
  if (c >= 58 && c <= 69) return static_cast<Key>(static_cast<int>(Key::F1) + (c - 58));     // F1..F12
  if (c >= 89 && c <= 97) return static_cast<Key>(static_cast<int>(Key::Keypad1) + (c - 89));  // keypad 1..9
  switch (c) {
    case 39: return Key::Num0;
    case 40: return Key::Return;
    case 41: return Key::Escape;
    case 42: return Key::Backspace;
    case 43: return Key::Tab;
    case 44: return Key::Space;
    case 45: return Key::Minus;
    case 46: return Key::Equals;
    case 47: return Key::LeftBracket;
    case 48: return Key::RightBracket;
    case 49: return Key::Backslash;
    case 51: return Key::Semicolon;
    case 52: return Key::Apostrophe;
    case 53: return Key::Grave;
    case 54: return Key::Comma;
    case 55: return Key::Period;
    case 56: return Key::Slash;
    case 73: return Key::Insert;
    case 74: return Key::Home;
    case 75: return Key::PageUp;
    case 76: return Key::Delete;
    case 77: return Key::End;
    case 78: return Key::PageDown;
    case 79: return Key::Right;
    case 80: return Key::Left;
    case 81: return Key::Down;
    case 82: return Key::Up;
    case 84: return Key::KeypadDivide;
    case 85: return Key::KeypadMultiply;
    case 86: return Key::KeypadMinus;
    case 87: return Key::KeypadPlus;
    case 88: return Key::KeypadEnter;
    case 98: return Key::Keypad0;
    case 99: return Key::KeypadPeriod;
    case 224: return Key::LCtrl;
    case 225: return Key::LShift;
    case 226: return Key::LAlt;
    case 228: return Key::RCtrl;
    case 229: return Key::RShift;
    case 230: return Key::RAlt;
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
