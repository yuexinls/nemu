// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/emu_thread.h"

#include <algorithm>
#include <chrono>
#include <utility>

#ifdef _WIN32
// winmm: without this, Windows rounds every wait up to its 15.6 ms timer tick.
extern "C" __declspec(dllimport) unsigned __stdcall timeBeginPeriod(unsigned);
extern "C" __declspec(dllimport) unsigned __stdcall timeEndPeriod(unsigned);
#endif

namespace emu::frontend {

namespace {
u64 now_ns() {
  return static_cast<u64>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace

EmulationThread::EmulationThread(Console& console, AfterStep after_step)
    : console_(console), after_step_(std::move(after_step)), ports_(static_cast<int>(console.ports().size())) {}

EmulationThread::~EmulationThread() { stop(); }

void EmulationThread::set_input(int port, const InputState& state) {
  if (port < 0 || port >= kPorts) return;
  std::lock_guard<std::mutex> lock(input_mutex_);
  input_[static_cast<size_t>(port)] = state;
}

void EmulationThread::step() {
  if (!paused_ && console_.loaded()) {
    std::vector<InputState> input;
    {
      std::lock_guard<std::mutex> lock(input_mutex_);
      input = input_;
    }
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    Clock::duration emulate{}, hooks{};
    const int n = frames_per_step_;
    for (int i = 0; i < n; ++i) {
      const auto a = Clock::now();
      std::vector<InputState> frame_input = input;  // (per frame: a recording sees, a replay sets, each one)
      if (frame_input_) frame_input_(console_, frame_input);
      for (int p = 0; p < ports_ && p < kPorts; ++p) console_.set_input(p, frame_input[static_cast<size_t>(p)]);
      console_.run_frame();
      const auto b = Clock::now();
      if (each_frame_) each_frame_(console_);
      emulate += b - a;
      hooks += Clock::now() - b;
    }
    const auto t1 = Clock::now();
    if (after_step_) after_step_(console_, n);
    const auto t2 = Clock::now();
    ++steps_;
    publish();
    if (frame_ready_) frame_ready_();
    const auto t3 = Clock::now();
    auto ms = [](Clock::duration d) { return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()); };
    if (slow_step_ && ms(t3 - t0) >= kSlowStepMs)
      slow_step_("slow step (" + std::to_string(ms(t3 - t0)) + " ms): emulation " + std::to_string(ms(emulate)) +
                 " ms, per-frame hooks (achievements) " + std::to_string(ms(hooks)) + " ms, cheats/audio " +
                 std::to_string(ms(t2 - t1)) + " ms, picture hand-off " + std::to_string(ms(t3 - t2)) + " ms");
  }
}

void EmulationThread::publish() {
  const VideoFrame v = console_.video();
  if (!v.pixels) return;
  FrameCopy& b = buffers_[back_];
  b.width = v.width;
  b.height = v.height;
  b.display_width = v.display_width > 0 ? v.display_width : v.width;
  b.display_height = v.display_height > 0 ? v.display_height : v.height;
  b.serial = steps_;
  b.pixels.resize(static_cast<size_t>(v.width) * static_cast<size_t>(v.height));
  const int pitch = v.pitch > 0 ? v.pitch : v.width;
  for (int y = 0; y < v.height; ++y) {
    const u32* row = v.pixels + static_cast<size_t>(y) * static_cast<size_t>(pitch);
    std::copy(row, row + v.width, b.pixels.begin() + static_cast<std::ptrdiff_t>(y) * v.width);
  }
  std::lock_guard<std::mutex> lock(swap_mutex_);
  std::swap(back_, ready_);
  fresh_ = true;
}

bool EmulationThread::take_frame(FrameCopy& out) {
  {
    std::lock_guard<std::mutex> lock(swap_mutex_);
    if (!fresh_) return false;
    std::swap(ready_, front_);
    fresh_ = false;
  }
  out = buffers_[front_];  // front_ belongs to the reader until its next swap
  return true;
}

void EmulationThread::call(const std::function<void(Console&)>& fn) {
  if (!running_) {
    fn(console_);
    return;
  }
  std::lock_guard<std::mutex> serial(call_mutex_);
  std::unique_lock<std::mutex> lock(work_mutex_);
  pending_ = &fn;
  done_ = false;
  work_cv_.notify_all();
  work_cv_.wait(lock, [&] { return done_; });
  pending_ = nullptr;
}

void EmulationThread::start(u64 period_ns) {
  if (running_) return;
  quit_ = false;
  running_ = true;
  worker_ = std::thread([this, period_ns] { loop(period_ns); });
}

void EmulationThread::stop() {
  if (!running_) return;
  {
    std::lock_guard<std::mutex> lock(work_mutex_);
    quit_ = true;
    work_cv_.notify_all();
  }
  worker_.join();
  running_ = false;
}

void EmulationThread::loop(u64 period_ns) {
#ifdef _WIN32
  timeBeginPeriod(1);
  struct End {
    ~End() { timeEndPeriod(1); }
  } end;
#endif
  FramePacer pacer(period_ns);
  bool fallback = false;  // display sync on, but the ticks stopped: keeping time ourselves
  for (;;) {
    step();
    // Wait for the next tick (display sync) or the rest of the frame period,
    // but wake at once for a call() (it runs between frames, so it never
    // waits a whole frame) or stop().
    const u64 now = now_ns();
    const bool sync = display_sync_ && !fallback;
    const u64 deadline = now + (sync ? period_ns * 3 / 2 : pacer.next_wait(now));
    std::unique_lock<std::mutex> lock(work_mutex_);
    for (;;) {
      if (quit_) return;
      if (pending_ && !done_) {
        (*pending_)(console_);
        done_ = true;
        work_cv_.notify_all();
        continue;
      }
      if (display_sync_ && pending_ticks_ > 0) {
        --pending_ticks_;
        fallback = false;
        pacer.reset();  // the clock restarts from here if the ticks stop
        break;
      }
      const u64 t = now_ns();
      if (t >= deadline) {
        if (sync) fallback = true;
        break;
      }
      work_cv_.wait_for(lock, std::chrono::nanoseconds(deadline - t));
    }
    if (!display_sync_) fallback = false;
  }
}

void EmulationThread::set_display_sync(bool on) {
  std::lock_guard<std::mutex> lock(work_mutex_);
  display_sync_ = on;
  pending_ticks_ = 0;
  work_cv_.notify_all();
}

void EmulationThread::tick(int steps) {
  if (steps <= 0) return;
  std::lock_guard<std::mutex> lock(work_mutex_);
  if (!display_sync_) return;
  pending_ticks_ = std::min(pending_ticks_ + steps, 2);
  work_cv_.notify_all();
}

}  // namespace emu::frontend
