// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/emu_thread.h"

#include <chrono>
#include <utility>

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
    {
      std::lock_guard<std::mutex> lock(input_mutex_);
      for (int p = 0; p < ports_ && p < kPorts; ++p) console_.set_input(p, input_[static_cast<size_t>(p)]);
    }
    const int n = frames_per_step_;
    for (int i = 0; i < n; ++i) console_.run_frame();
    if (after_step_) after_step_(console_, n);
    ++steps_;
    publish();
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
  FramePacer pacer(period_ns);
  for (;;) {
    step();
    // Wait out the rest of the frame period, but wake at once for a call()
    // (it runs between frames, so it never waits a whole frame) or stop().
    const u64 deadline = now_ns() + pacer.next_wait(now_ns());
    std::unique_lock<std::mutex> lock(work_mutex_);
    for (;;) {
      if (quit_) return;
      if (pending_ && !done_) {
        (*pending_)(console_);
        done_ = true;
        work_cv_.notify_all();
        continue;
      }
      const u64 t = now_ns();
      if (t >= deadline) break;
      work_cv_.wait_for(lock, std::chrono::nanoseconds(deadline - t));
    }
  }
}

}  // namespace emu::frontend
