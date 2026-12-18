// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/console.h"
#include "common/core_registry.h"
#include "frontend/audio_output.h"
#include "frontend/cheats.h"
#include "frontend/emu_thread.h"
#include "frontend/input_map.h"

namespace emu::frontend {

// A game being played, independent of any user interface: picking the core,
// patches, battery saves, save states, screenshots, sound, and (optionally)
// the emulation thread. The SDL program (App) and the Qt shell are both thin
// layers over this. It reports through two callbacks: on_message for status
// lines ("State saved (slot 1)"), on_error for failures the user must see.
//
// Files, all named after the game "<stem>": battery saves "<stem>.<ext>", one
// per persistent memory region, written when changed (checked every
// kSaveRamCheckFrames frames and on load/quit); save states "<stem>.state<slot>"
// (common/state_file.h); screenshots "<stem>_NNN.png". Where: with `organized`
// (the programs since M12), in data_dir/saves/<system>/, data_dir/states/<system>/
// and data_dir/screenshots/<system>/, copying a game's old files from beside it
// the first time (import_beside_game); else all in data_dir, or beside the game. A patch "<stem>.bps" or "<stem>.ips" beside the
// game is applied in memory when it loads.
//
// Sound: each step's samples go to the AudioOutput (nothing while paused,
// muted or fast-forwarding). The console's output rate is nudged by up to
// kMaxRateAdjust so that the output's queue hovers around kAudioTargetSeconds;
// a starved queue is primed with a little silence so it does not crackle.
//
// Threaded mode: an EmulationThread runs the console at its frame rate;
// everything that touches the console runs on it between frames, and frames
// come out through take_frame(). Without it, the caller runs run_step().
class Session {
 public:
  struct Options {
    std::string data_dir;   // saves, states, screenshots; empty = beside the game
    bool mute = false;
    std::vector<std::pair<std::string, int>> core_options;  // {id, choice}, applied before each load
    bool threaded = false;
    bool pace = true;       // threaded mode: hold the console's frame rate (tests turn this off)
    bool organized = false;           // subfolders per kind and system in data_dir
    bool import_beside_game = false;  // with organized: copy old files from beside the game
  };
  static constexpr int kImportSlots = 9;  // state slots looked for beside the game
  static constexpr double kAudioTargetSeconds = 0.05;
  static constexpr double kMaxRateAdjust = 0.005;
  static constexpr int kFastForwardFactor = 4;
  static constexpr int kSaveRamCheckFrames = 60;

  std::function<void(const std::string&)> on_message;
  std::function<void(const std::string&)> on_error;
  // Threaded mode: called on the emulation thread when a new frame is ready.
  std::function<void()> on_frame;

  // Runs whatever the registry recognizes; a core is created on the first load
  // and replaced when a game for another system is loaded.
  Session(AudioOutput& audio, const CoreRegistry& registry, Options options);
  // Always runs this one console.
  Session(AudioOutput& audio, Console& console, Options options);
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  // On failure reports through on_error and leaves the previous game running.
  bool load(const std::string& path);
  // Stops the game (saves written, the worker stopped); the core stays for the next load.
  void close();
  bool has_game() const { return !game_path_.empty(); }
  const std::string& game_path() const { return game_path_; }
  std::string game_name() const;  // the file name without folder and extension
  Console* console() { return console_; }
  double frame_rate() const;      // of the current core (60.0988 when there is none)
  const std::vector<DeviceDesc>& devices() const { return devices_; }  // plugged, per port

  void set_input(const InputMapper& input);
  void set_paused(bool paused);
  bool paused() const { return paused_; }
  void set_fast_forward(bool on);
  bool fast_forward() const { return fast_forward_; }
  void set_muted(bool muted);
  bool muted() const { return muted_; }
  bool audio_available() const { return audio_open_; }
  // 0 (silent) to 100 (as the console makes it). Any thread.
  void set_volume(int percent) { volume_ = percent < 0 ? 0 : percent > 100 ? 100 : percent; }
  int volume() const { return volume_; }
  double audio_rate_scale() const { return rate_scale_; }

  // Unthreaded: one step (1 frame, or kFastForwardFactor while fast-forwarding)
  // on the caller's thread, then sound and battery-save upkeep. Nothing when
  // paused or without a game.
  void run_step();
  VideoFrame frame() const;  // unthreaded: the console's current picture (empty without a game)

  // Threaded: the worker runs the steps. Call upkeep() regularly from the
  // interface's loop (it writes battery saves every kSaveRamCheckFrames steps).
  bool threaded() const { return thread_ != nullptr; }
  bool take_frame(FrameCopy& out) { return thread_ && thread_->take_frame(out); }
  u64 steps() const { return thread_ ? thread_->steps() : 0; }
  void upkeep();
  // Threaded: let the display's vsync drive the steps (see EmulationThread).
  // Both are safe from any thread (the Qt shell calls them on its render thread).
  void set_display_sync(bool on);
  void tick(int steps);

  // Commands; each reports its outcome through on_message.
  void reset();
  void save_state(int slot);
  void load_state(int slot);
  void screenshot();
  void flush_saves();  // writes each battery save that changed
  // The game's active cheats (replacing the previous set; cleared by load()).
  // False, with a message, if the console cannot apply some of them.
  bool set_cheats(const std::vector<Cheat>& cheats);
  // A core option ({id, choice}): kept for every later load (and new cores),
  // and applied to the running console now (a core without it ignores it).
  void set_core_option(const std::string& id, int choice);
  int core_option(const std::string& id, int fallback) const {
    for (const auto& [k, v] : options_.core_options)
      if (k == id) return v;
    return fallback;
  }
  // Mods: patches applied in order when a game loads, after the one beside
  // the game (load() takes them for that game only).
  void set_load_patches(std::vector<std::string> paths) { load_patches_ = std::move(paths); }
  // Called after every emulated frame (on the emulation thread in threaded
  // mode): achievements are checked there. Set it before the first load.
  std::function<void(Console&)> each_frame;
  // Diagnostics (to a log, not the player): a step of the emulation that took
  // far longer than a frame, with where the time went.
  std::function<void(const std::string&)> on_log;

  std::string state_path(int slot) const;
  std::string save_path(const std::string& ext) const;

 private:
  struct SaveFile {
    std::string region_id, ext;
    std::vector<u8> on_disk;
  };
  void message(const std::string& m) {
    if (on_message) on_message(m);
  }
  void error(const std::string& m) {
    if (on_error) on_error(m);
  }
  void on_core(const std::function<void(Console&)>& fn);  // on the worker in threaded mode
  void start_thread();
  void open_audio_for(Console& c);
  void apply_core_options(Console& c);
  void read_saves();
  void pump_audio();
  void do_save_state(int slot);
  void do_load_state(int slot);
  void do_screenshot();
  void do_flush_saves();
  void apply_ram_cheats();  // on the worker (or the caller's thread unthreaded) after each step
  std::string data_path(const char* kind, const std::string& name) const;
  std::string firmware_dir() const;
  void import_beside_game();
  static std::string file_name(const std::string& path);

  class FileWriter;  // battery saves are written on a thread of their own (session.cpp)
  std::unique_ptr<FileWriter> writer_;
  void report_write_failures();

  AudioOutput& audio_;
  const CoreRegistry* registry_ = nullptr;
  std::unique_ptr<Console> owned_;
  Console* console_ = nullptr;
  Options options_;
  std::vector<DeviceDesc> devices_;
  std::vector<SaveFile> saves_;
  std::vector<Cheat> ram_cheats_;  // worker-owned once set (set through on_core)
  std::vector<std::string> load_patches_;
  std::string game_path_;

  std::atomic<bool> paused_{false};
  std::atomic<bool> fast_forward_{false};
  std::atomic<bool> muted_{false};
  std::atomic<int> volume_{100};
  bool audio_open_ = false;
  int audio_rate_ = 0;
  double rate_scale_ = 1.0;
  size_t audio_target_ = 0;
  std::vector<s16> audio_buf_ = std::vector<s16>(2 * 4096);
  int frames_since_check_ = 0;

  std::unique_ptr<EmulationThread> thread_;  // replaced only on the owner's thread, under thread_mutex_
  std::mutex thread_mutex_;                  // for tick() / set_display_sync() from other threads
  std::atomic<bool> display_sync_{false};
  u64 steps_at_flush_ = 0;
};

}  // namespace emu::frontend
