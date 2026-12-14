// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/console.h"
#include "common/core_registry.h"
#include "frontend/emu_thread.h"
#include "frontend/frame_pacer.h"
#include "frontend/input_map.h"
#include "frontend/platform.h"

namespace emu::frontend {

// The emulator program minus the windowing library: main loop, input, hotkeys,
// save states, screenshots, pacing. Console-agnostic: it talks to cores only
// through the Console interface, and picks the core for a file through a
// CoreRegistry. Knows nothing about SDL.
//
// Hotkeys:  Esc quit | P pause | R reset | M mute | F5 save state | F8 load state |
//           1-4 pick the save slot | Tab (hold) fast-forward x4 |
//           F11 fullscreen | F12 screenshot (.bmp) | drop a ROM on the window to load it
//
// Patches: "<game>.bps" or "<game>.ips" beside the game is applied in memory
// when it loads (the file itself is never changed).
//
// Battery saves: each persistent memory region of the core is read from
// "<game>.<ext>" when the game loads and written back whenever it has changed:
// checked once a second of emulation, and when the user quits, loads another
// game, or the App is destroyed.
//
// Save states: "<game>.state<slot>", a common/state_file.h file (system id,
// time, thumbnail) around the core's own payload.
//
// Threaded mode (Options::threaded): the console runs on an EmulationThread,
// paced at its own frame rate; step() then only handles events and input and
// presents the newest finished frame. Everything that touches the console
// (reset, states, screenshots, battery saves) runs on the emulation thread
// between frames, and audio is fed from there.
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
    bool pace = true;        // hold the console's frame rate (tests turn this off)
    std::string data_dir;    // where saves, states and screenshots go; empty = next to the game
    bool mute = false;       // start with sound off (M toggles)
    // Core options (Console::options()), applied whenever a core is created
    // and before each load: {option id, choice index}.
    std::vector<std::pair<std::string, int>> core_options;
    // Run the console on its own thread (see above). Off by default.
    bool threaded = false;
  };
  static constexpr double kAudioTargetSeconds = 0.05;
  static constexpr double kMaxRateAdjust = 0.005;
  static constexpr int kFastForwardFactor = 4;
  static constexpr int kSlots = 4;
  static constexpr int kSaveRamCheckFrames = 60;

  // Runs whatever the registry recognizes; a core is created on the first load
  // and replaced when a game for another system is loaded.
  App(Platform& platform, const CoreRegistry& registry, Options options);
  // Always runs this one console (tests, single-system tools).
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
  Console* console() { return console_; }
  bool threaded() const { return thread_ != nullptr; }  // a worker is running the console
  std::string state_path(int slot) const;
  std::string save_path(const std::string& ext) const;  // "<game>.<ext>" in the data folder
  std::string save_ram_path() const { return save_path("sav"); }
  // Writes each battery save that changed since it was last read or written.
  void flush_save_ram();
  bool audio_available() const { return audio_open_; }
  bool muted() const { return muted_; }
  double audio_rate_scale() const { return rate_scale_; }

 private:
  struct SaveFile {
    std::string region_id, ext;
    std::vector<u8> on_disk;  // the contents as last read or written
  };

  void handle(const Event& e);
  void hotkey(Key k);
  void save_state();
  void load_state();
  void screenshot();
  void notify(const std::string& message);
  void update_title(u64 now, u64 frames);
  void pump_audio();
  // Runs fn with the console: on the emulation thread in threaded mode.
  void on_core(const std::function<void(Console&)>& fn);
  void start_thread();
  // Runs fn where the console may be used (it uses the console through the
  // App's own members), or says that no game is loaded.
  void with_core_or_notify(const std::function<void()>& fn);
  void open_audio_for(Console& c);
  void apply_core_options(Console& c);
  void read_saves();
  std::string data_path(const std::string& file_name) const;

  Platform& platform_;
  const CoreRegistry* registry_ = nullptr;
  std::unique_ptr<Console> owned_;  // with a registry: the current core
  Console* console_ = nullptr;
  Options options_;
  InputMapper input_;
  FramePacer pacer_;
  std::vector<DeviceDesc> devices_;  // what is plugged into each port of the current core
  std::vector<SaveFile> saves_;

  std::string rom_path_;
  bool quit_ = false;
  bool paused_ = false;
  std::atomic<bool> fast_forward_{false};
  int slot_ = 1;
  int frames_since_ram_check_ = 0;
  std::vector<u32> blank_ = std::vector<u32>(256 * 240, 0);

  bool audio_open_ = false;
  int audio_rate_ = 0;
  std::atomic<bool> muted_{false};
  double rate_scale_ = 1.0;
  size_t audio_target_ = 0;  // frames
  std::vector<s16> audio_buf_ = std::vector<s16>(2 * 4096);

  std::unique_ptr<EmulationThread> thread_;
  FrameCopy shown_;              // threaded mode: the frame on screen
  bool have_shown_ = false;
  u64 steps_at_flush_ = 0;
  u64 steps_at_title_ = 0;

  std::string message_;
  u64 message_until_ns_ = 0;
  std::string last_title_;
  u64 fps_window_start_ = 0;
  int fps_frames_ = 0;
  double fps_ = 0;
};

}  // namespace emu::frontend
