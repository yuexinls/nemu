// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>
#include <utility>
#include <vector>

#include "common/console.h"
#include "common/core_registry.h"
#include "frontend/frame_pacer.h"
#include "frontend/input_map.h"
#include "frontend/platform.h"
#include "frontend/session.h"

namespace emu::frontend {

// The SDL program's main loop, minus SDL itself: platform events, hotkeys,
// the window title, presentation and pacing, over a Session that does the
// actual game handling (see session.h). Knows nothing about SDL.
//
// Hotkeys:  Esc quit | P pause | R reset | M mute | F5 save state | F8 load state |
//           1-4 pick the save slot | Tab (hold) fast-forward x4 |
//           F11 fullscreen | F12 screenshot (.png) | drop a game on the window to load it
// Status messages show in the title for two seconds; errors in a message box.
class App {
 public:
  struct Options {
    bool pace = true;        // hold the console's frame rate (tests turn this off)
    std::string data_dir;    // where saves, states and screenshots go; empty = next to the game
    bool mute = false;       // start with sound off (M toggles)
    std::vector<std::pair<std::string, int>> core_options;  // {option id, choice}
    bool threaded = false;   // run the console on its own thread
    bool organized = false;  // saves/, states/, screenshots/ per system in data_dir (see Session)
    bool import_beside_game = false;
  };
  static constexpr double kAudioTargetSeconds = Session::kAudioTargetSeconds;
  static constexpr double kMaxRateAdjust = Session::kMaxRateAdjust;
  static constexpr int kFastForwardFactor = Session::kFastForwardFactor;
  static constexpr int kSlots = 4;
  static constexpr int kSaveRamCheckFrames = Session::kSaveRamCheckFrames;

  App(Platform& platform, const CoreRegistry& registry, Options options);
  App(Platform& platform, Console& console, Options options);
  App(Platform& platform, Console& console) : App(platform, console, Options{}) {}
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  bool load_rom(const std::string& path);

  // One iteration of the main loop: events, emulation, presentation, pacing.
  // Returns false once the user asked to quit.
  bool step();
  void run() {
    while (step()) {
    }
  }

  Session& session() { return session_; }
  bool paused() const { return session_.paused(); }
  bool has_rom() const { return session_.has_game(); }
  int slot() const { return slot_; }
  Console* console() { return session_.console(); }
  bool threaded() const { return session_.threaded(); }
  std::string state_path(int slot) const { return session_.state_path(slot); }
  std::string save_path(const std::string& ext) const { return session_.save_path(ext); }
  std::string save_ram_path() const { return session_.save_path("sav"); }
  void flush_save_ram() { session_.flush_saves(); }
  bool audio_available() const { return session_.audio_available(); }
  bool muted() const { return session_.muted(); }
  double audio_rate_scale() const { return session_.audio_rate_scale(); }

 private:
  static Session::Options session_options(const Options& o);
  void wire();
  void handle(const Event& e);
  void hotkey(Key k);
  void notify(const std::string& message);
  void update_title(u64 now, u64 frames);

  Platform& platform_;
  Options options_;
  Session session_;
  InputMapper input_;
  FramePacer pacer_;

  bool quit_ = false;
  int slot_ = 1;
  std::vector<u32> blank_ = std::vector<u32>(256 * 240, 0);
  FrameCopy shown_;  // threaded mode: the frame on screen
  bool have_shown_ = false;
  u64 steps_at_title_ = 0;

  std::string message_;
  u64 message_until_ns_ = 0;
  std::string last_title_;
  u64 fps_window_start_ = 0;
  int fps_frames_ = 0;
  double fps_ = 0;
};

}  // namespace emu::frontend
