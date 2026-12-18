// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Runs a console on its own thread, so the user interface (an SDL window now,
// Qt Quick later) never waits for emulation and emulation never waits for the
// interface. What crosses between the two:
//   - input: set_input() stores the latest state per port; the worker applies
//     it before each frame;
//   - video: after each frame the worker copies the picture into a triple
//     buffer, so take_frame() always gets the newest finished frame and
//     neither side ever blocks on the other;
//   - audio and per-frame upkeep: hooks run on the worker after each step;
//   - everything else (load, reset, states, saves, options): call() runs a
//     function on the worker between frames and waits for it.
// Without start(), nothing runs in the background: step() and call() run on
// the caller's thread, which is how the tests drive it deterministically.
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/console.h"
#include "frontend/frame_pacer.h"

namespace emu::frontend {

struct FrameCopy {
  std::vector<u32> pixels;  // width x height, rows back to back
  int width = 0, height = 0, display_width = 0, display_height = 0;
  u64 serial = 0;           // which step produced it (1, 2, ...)
  VideoFrame view() const {
    return {pixels.data(), width, height, width, display_width, display_height};
  }
};

class EmulationThread {
 public:
  // Run on the worker after every step (audio, save upkeep...). `frames` is how
  // many frames the step ran (more than 1 while fast-forwarding).
  using AfterStep = std::function<void(Console&, int frames)>;
  static constexpr int kPorts = 4;

  EmulationThread(Console& console, AfterStep after_step = {});
  ~EmulationThread();
  EmulationThread(const EmulationThread&) = delete;
  EmulationThread& operator=(const EmulationThread&) = delete;

  // Background loop, paced at `period_ns` per step (as FramePacer does).
  void start(u64 period_ns);
  void stop();
  bool running() const { return running_; }

  void set_input(int port, const InputState& state);
  void set_paused(bool paused) { paused_ = paused; }

  // Display sync: instead of keeping its own time, the worker runs one step per
  // tick() (from the display's vsync), so frames line up with screen refreshes.
  // If no tick comes for 1.5 frame periods (window minimized, no vsync), it
  // falls back to its own clock until ticks come again. Thread-safe.
  void set_display_sync(bool on);
  bool display_sync() const { return display_sync_; }
  void tick(int steps = 1);  // at most 2 steps are kept waiting
  // Called on the worker after each new frame is ready for take_frame(). Set before start().
  void set_frame_ready(std::function<void()> fn) { frame_ready_ = std::move(fn); }
  // Called on the worker after every emulated frame (each one of a fast-forward
  // step too), before the step's own hook. Set before start().
  void set_each_frame(std::function<void(Console&)> fn) { each_frame_ = std::move(fn); }
  // Before each frame: the inputs it will get (the latest from set_input,
  // per port), which the function may read (recording) or replace (replay).
  void set_frame_input(std::function<void(Console&, std::vector<InputState>&)> fn) { frame_input_ = std::move(fn); }
  // Called (on the worker) when a step took longer than kSlowStepMs, with where
  // the time went: for the log, when a player sees a freeze.
  static constexpr int kSlowStepMs = 100;
  void set_slow_step(std::function<void(const std::string&)> fn) { slow_step_ = std::move(fn); }
  void set_frames_per_step(int n) { frames_per_step_ = n < 1 ? 1 : n; }

  // Runs `fn` on the worker between steps and returns when it is done. Inline
  // when the thread is not running. Do not call from inside a hook.
  void call(const std::function<void(Console&)>& fn);

  // One step on the calling thread: input, frames, hook, frame copy. The
  // background loop calls this; tests call it directly.
  void step();

  // Copies out the newest finished frame if there is one the caller has not
  // taken yet.
  bool take_frame(FrameCopy& out);
  u64 steps() const { return steps_; }

 private:
  void loop(u64 period_ns);
  void publish();

  Console& console_;
  AfterStep after_step_;
  std::function<void(Console&)> each_frame_;
  std::function<void(Console&, std::vector<InputState>&)> frame_input_;
  std::function<void(const std::string&)> slow_step_;
  int ports_;  // a core's port layout does not change once it exists

  std::mutex input_mutex_;
  std::vector<InputState> input_ = std::vector<InputState>(kPorts);
  std::atomic<bool> paused_{false};
  std::atomic<bool> display_sync_{false};
  int pending_ticks_ = 0;  // under work_mutex_
  std::function<void()> frame_ready_;
  std::atomic<int> frames_per_step_{1};

  // Triple buffer: the worker fills `back`, then swaps it with `ready`; the
  // reader swaps `ready` with `front`. Indices change only under swap_mutex_.
  std::mutex swap_mutex_;
  FrameCopy buffers_[3];
  int back_ = 0, ready_ = 1, front_ = 2;
  bool fresh_ = false;

  // call(): one pending function at a time.
  std::mutex call_mutex_;      // serializes callers
  std::mutex work_mutex_;
  std::condition_variable work_cv_;
  const std::function<void(Console&)>* pending_ = nullptr;
  bool done_ = false;

  std::thread worker_;
  std::atomic<bool> running_{false};
  std::atomic<bool> quit_{false};
  std::atomic<u64> steps_{0};
};

}  // namespace emu::frontend
