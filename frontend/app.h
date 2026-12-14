// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>
#include <vector>

#include "common/console.h"
#include "frontend/frame_pacer.h"
#include "frontend/input_map.h"
#include "frontend/platform.h"

namespace emu::frontend {

// The emulator program minus the windowing library: main loop, input, hotkeys,
// save states, screenshots, pacing. Console-agnostic (the key layout is NES for
// now); knows nothing about SDL.
//
// Hotkeys:  Esc quit | P pause | R reset | M mute | F5 save state | F8 load state |
//           1-4 pick the save slot | Tab (hold) fast-forward x4 |
//           F11 fullscreen | F12 screenshot (.bmp) | drop a ROM on the window to load it
//
// Battery saves: a cartridge's save memory is read from <rom name>.sav when the
// ROM loads and written back whenever it has changed: checked once a second of
// emulation, and when the user quits, loads another ROM, or the App is destroyed.
//
// Sound: everything the console produced in a frame goes to the platform's
// queue (nothing while paused, muted or fast-forwarding). Video timing paces the
// emulator; to keep the two clocks from drifting apart, the console's output
// rate is nudged by up to kMaxRateAdjust so that the queue hovers around
// kAudioTargetSeconds. A starved queue is primed with a little silence so it
// does not crackle.
class App {
 public:
  struct Options {
    bool pace = true;        // hold the NTSC frame rate (tests turn this off)
    std::string data_dir;    // where states and screenshots go; empty = next to the ROM
    bool mute = false;       // start with sound off (M toggles)
  };
  static constexpr double kAudioTargetSeconds = 0.05;
  static constexpr double kMaxRateAdjust = 0.005;
  static constexpr int kFastForwardFactor = 4;
  static constexpr int kSlots = 4;

  App(Platform& platform, Console& console, Options options);
  App(Platform& platform, Console& console) : App(platform, console, Options{}) {}
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  bool load_rom(const std::string& path);  // reports failures through Platform::show_error

  // One iteration of the main loop: events, emulation, presentation, pacing.
  // Returns false once the user asked to quit.
  bool step();
  void run() {
    while (step()) {
    }
  }

  bool paused() const { return paused_; }
  bool has_rom() const { return !rom_path_.empty(); }
  int slot() const { return slot_; }
  std::string state_path(int slot) const;
  std::string save_ram_path() const;
  // Writes the battery save if it changed since it was last read or written.
  void flush_save_ram();
  static constexpr int kSaveRamCheckFrames = 60;
  bool audio_available() const { return audio_open_; }
  bool muted() const { return muted_; }
  double audio_rate_scale() const { return rate_scale_; }

 private:
  void handle(const Event& e);
  void hotkey(Key k);
  void save_state();
  void load_state();
  void screenshot();
  void notify(const std::string& message);
  void update_title(u64 now);
  void pump_audio();
  std::string data_path(const std::string& file_name) const;

  Platform& platform_;
  Console& console_;
  Options options_;
  InputMapper input_;
  FramePacer pacer_;

  std::string rom_path_;
  bool quit_ = false;
  bool paused_ = false;
  bool fast_forward_ = false;
  int slot_ = 1;
  std::vector<u8> saved_ram_;  // the battery save as it is on disk
  int frames_since_ram_check_ = 0;
  bool audio_open_ = false;
  bool muted_ = false;
  double rate_scale_ = 1.0;
  size_t audio_target_ = 0;  // frames
  std::vector<s16> audio_buf_;
  std::vector<u32> blank_ = std::vector<u32>(256 * 240, 0);

  std::string message_;
  u64 message_until_ns_ = 0;
  std::string last_title_;
  u64 fps_window_start_ = 0;
  int fps_frames_ = 0;
  double fps_ = 0;
};

}  // namespace emu::frontend
