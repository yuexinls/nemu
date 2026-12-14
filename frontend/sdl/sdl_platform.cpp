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

PadButton to_pad_button(Uint8 b) {
  switch (b) {
    case SDL_CONTROLLER_BUTTON_A: return PadButton::South;
    case SDL_CONTROLLER_BUTTON_B: return PadButton::East;
    case SDL_CONTROLLER_BUTTON_X: return PadButton::West;
    case SDL_CONTROLLER_BUTTON_Y: return PadButton::North;
    case SDL_CONTROLLER_BUTTON_BACK: return PadButton::Back;
    case SDL_CONTROLLER_BUTTON_START: return PadButton::Start;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PadButton::DpadUp;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PadButton::DpadDown;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PadButton::DpadLeft;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PadButton::DpadRight;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PadButton::LeftShoulder;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PadButton::RightShoulder;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return PadButton::LeftStick;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return PadButton::RightStick;
    default: return PadButton::Unknown;
  }
}

// The left stick doubles as a D-pad, with hysteresis so that it does not chatter
// around the threshold.
constexpr int kStickPress = 16000;
constexpr int kStickRelease = 8000;

}  // namespace

SdlPlatform::SdlPlatform(const Config& config) {
  SDL_SetMainReady();
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) < 0)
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
  if (config.fullscreen) SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
  pad_ids_.fill(-1);
}

SdlPlatform::~SdlPlatform() {
  if (audio_device_) SDL_CloseAudioDevice(audio_device_);
  for (SDL_GameController* pad : pads_)
    if (pad) SDL_GameControllerClose(pad);
  if (texture_) SDL_DestroyTexture(texture_);
  if (renderer_) SDL_DestroyRenderer(renderer_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
}

// ---- events ---------------------------------------------------------------

void SdlPlatform::queue(Event::Type type, int slot, PadButton button) {
  Event e;
  e.type = type;
  e.pad = slot;
  e.button = button;
  pending_.push_back(e);
}

int SdlPlatform::slot_for_instance(int instance_id) const {
  for (int i = 0; i < kMaxPads; ++i)
    if (pads_[i] && pad_ids_[i] == instance_id) return i;
  return -1;
}

void SdlPlatform::open_pad(int device_index) {
  if (!SDL_IsGameController(device_index)) return;
  const int instance_id = static_cast<int>(SDL_JoystickGetDeviceInstanceID(device_index));
  if (slot_for_instance(instance_id) >= 0) return;  // already open
  for (int slot = 0; slot < kMaxPads; ++slot) {
    if (pads_[slot]) continue;
    SDL_GameController* pad = SDL_GameControllerOpen(device_index);
    if (!pad) return;
    pads_[slot] = pad;
    pad_ids_[slot] = instance_id;
    sticks_[slot] = Stick{};
    queue(Event::Type::PadAdded, slot, PadButton::Unknown);
    return;
  }
}

void SdlPlatform::close_pad(int instance_id) {
  const int slot = slot_for_instance(instance_id);
  if (slot < 0) return;
  SDL_GameControllerClose(pads_[slot]);
  pads_[slot] = nullptr;
  pad_ids_[slot] = -1;
  sticks_[slot] = Stick{};
  queue(Event::Type::PadRemoved, slot, PadButton::Unknown);
}

void SdlPlatform::stick_axis(int slot, int axis, int value) {
  // Every axis also goes out raw, for analog inputs.
  Event raw;
  raw.type = Event::Type::PadAxis;
  raw.pad = slot;
  raw.value = value;
  switch (axis) {
    case SDL_CONTROLLER_AXIS_LEFTX: raw.axis = PadAxis::LeftX; break;
    case SDL_CONTROLLER_AXIS_LEFTY: raw.axis = PadAxis::LeftY; break;
    case SDL_CONTROLLER_AXIS_RIGHTX: raw.axis = PadAxis::RightX; break;
    case SDL_CONTROLLER_AXIS_RIGHTY: raw.axis = PadAxis::RightY; break;
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: raw.axis = PadAxis::TriggerLeft; break;
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: raw.axis = PadAxis::TriggerRight; break;
    default: raw.axis = PadAxis::Count_; break;
  }
  if (raw.axis != PadAxis::Count_) pending_.push_back(raw);
  // The left stick doubles as a D-pad, with hysteresis.
  Stick& s = sticks_[slot];
  auto update = [&](bool& state, bool want_press, bool want_release, PadButton button) {
    if (!state && want_press) {
      state = true;
      queue(Event::Type::PadDown, slot, button);
    } else if (state && want_release) {
      state = false;
      queue(Event::Type::PadUp, slot, button);
    }
  };
  if (axis == SDL_CONTROLLER_AXIS_LEFTX) {
    update(s.left, value < -kStickPress, value > -kStickRelease, PadButton::DpadLeft);
    update(s.right, value > kStickPress, value < kStickRelease, PadButton::DpadRight);
  } else if (axis == SDL_CONTROLLER_AXIS_LEFTY) {  // SDL: up is negative
    update(s.up, value < -kStickPress, value > -kStickRelease, PadButton::DpadUp);
    update(s.down, value > kStickPress, value < kStickRelease, PadButton::DpadDown);
  }
}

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
    case SDL_CONTROLLERDEVICEADDED:
      open_pad(e.cdevice.which);  // `which` is a device index here
      break;
    case SDL_CONTROLLERDEVICEREMOVED:
      close_pad(e.cdevice.which);  // ... but an instance id here
      break;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP: {
      const int slot = slot_for_instance(static_cast<int>(e.cbutton.which));
      const PadButton b = to_pad_button(e.cbutton.button);
      if (slot >= 0 && b != PadButton::Unknown)
        queue(e.type == SDL_CONTROLLERBUTTONDOWN ? Event::Type::PadDown : Event::Type::PadUp, slot, b);
      break;
    }
    case SDL_CONTROLLERAXISMOTION: {
      const int slot = slot_for_instance(static_cast<int>(e.caxis.which));
      if (slot >= 0) stick_axis(slot, e.caxis.axis, e.caxis.value);
      break;
    }
    case SDL_DROPFILE: {
      Event ev;
      ev.type = Event::Type::DropFile;
      ev.path = e.drop.file;
      SDL_free(e.drop.file);
      pending_.push_back(ev);
      break;
    }
    default:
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
// SDL's queue API: the App pushes finished samples, SDL's audio thread plays
// them. allowed_changes = 0 makes SDL convert if the device wants another
// format or rate, so the App always deals in its own.

bool SdlPlatform::open_audio(int rate) {
  if (audio_device_) {  // a core with another rate: reopen
    SDL_CloseAudioDevice(audio_device_);
    audio_device_ = 0;
  }
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return false;
  SDL_AudioSpec want{};
  want.freq = rate;
  want.format = AUDIO_S16SYS;
  want.channels = 2;
  want.samples = 512;  // device buffer: ~11 ms at 48 kHz
  SDL_AudioSpec have{};
  audio_device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!audio_device_) return false;
  SDL_PauseAudioDevice(audio_device_, 0);
  return true;
}

void SdlPlatform::queue_audio(const s16* frames, size_t count) {
  if (audio_device_) SDL_QueueAudio(audio_device_, frames, static_cast<Uint32>(count * 2 * sizeof(s16)));
}

size_t SdlPlatform::audio_queued() {
  return audio_device_ ? SDL_GetQueuedAudioSize(audio_device_) / (2 * sizeof(s16)) : 0;
}

void SdlPlatform::clear_audio() {
  if (audio_device_) SDL_ClearQueuedAudio(audio_device_);
}

}  // namespace emu::frontend
