// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// EmulationThread: deterministic behaviour without the thread, then the real
// thing: pacing, calls between frames, and whole frames only across threads.
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/tests/test_util.h"
#include "frontend/emu_thread.h"
#include "testcore/testcore.h"

using namespace emu;
using namespace emu::frontend;
using testcore::TestConsole;

namespace {

void load(TestConsole& c) {
  std::vector<u8> g = {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T', 1, 0, 0, 0, 0, 0, 0, 0, 0};
  std::string err;
  c.load(g.data(), g.size(), err);
}

// Row 0 of a test-console frame has red = (x + frame) & 255 away from the
// cursor: a frame copied while the next one was being drawn would break that.
bool whole(const FrameCopy& f) {
  if (f.pixels.size() < 64) return false;
  for (int x = 1; x < 64; ++x) {
    const u32 a = (f.pixels[static_cast<size_t>(x - 1)] >> 16) & 0xFF, b = (f.pixels[static_cast<size_t>(x)] >> 16) & 0xFF;
    if (((a + 1) & 0xFF) != b) return false;
  }
  return true;
}

template <class F>
bool wait_until(F done, int ms = 5000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

}  // namespace

int main(int, char**) {
  {  // without start(): everything on the caller's thread
    TestConsole c;
    load(c);
    int hook_frames = 0;
    EmulationThread t(c, [&](Console&, int n) { hook_frames += n; });
    FrameCopy f;
    CHECK(!t.take_frame(f));                // nothing produced yet
    InputState in;
    in.values[1] = 32767;
    t.set_input(0, in);
    t.step();
    CHECK_EQ(c.cursor_x(), 167);           // input applied before the frame
    CHECK(t.take_frame(f));
    CHECK_EQ(f.serial, 1u);
    CHECK(f.width == 320 && f.height == 240 && f.display_width == 320 && whole(f));
    CHECK(!t.take_frame(f));               // already taken
    t.set_frames_per_step(4);
    t.step();
    CHECK_EQ(c.frame_count(), 5u);
    CHECK_EQ(hook_frames, 5);
    t.set_paused(true);
    t.step();
    CHECK_EQ(c.frame_count(), 5u);         // paused: nothing runs, nothing published
    CHECK(t.take_frame(f) && f.serial == 2);
    CHECK(!t.take_frame(f));
    bool ran = false;
    t.call([&](Console& con) { ran = con.loaded(); });
    CHECK(ran);
    t.set_input(9, in);                    // out of range: ignored
    c.set_option("resolution", TestConsole::HiRes);
    t.set_paused(false);
    t.set_frames_per_step(1);
    t.step();
    CHECK(t.take_frame(f) && f.width == 640 && f.height == 480 && f.display_width == 320);
  }

  {  // the real thread
    TestConsole c;
    load(c);
    std::mutex id_mutex;
    std::thread::id worker_id;
    EmulationThread t(c, [&](Console&, int) {
      std::lock_guard<std::mutex> lock(id_mutex);
      worker_id = std::this_thread::get_id();
    });
    t.start(2'000'000);  // 500 steps a second
    CHECK(t.running());
    CHECK(wait_until([&] { return t.steps() >= 20; }));
    // Frames read while the worker keeps drawing are always whole.
    int taken = 0, torn = 0;
    u64 last = 0;
    bool increasing = true;
    for (int i = 0; i < 2000 && taken < 50; ++i) {
      FrameCopy f;
      if (t.take_frame(f)) {
        ++taken;
        if (!whole(f)) ++torn;
        if (f.serial <= last) increasing = false;
        last = f.serial;
      }
      std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    CHECK(taken >= 20);
    CHECK_EQ(torn, 0);
    CHECK(increasing);
    // call() runs on the worker, between frames: no frame advances while it runs.
    std::thread::id call_id;
    bool steady = true;
    t.call([&](Console& con) {
      call_id = std::this_thread::get_id();
      const u32 f0 = static_cast<TestConsole&>(con).frame_count();
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      steady = static_cast<TestConsole&>(con).frame_count() == f0;
    });
    {
      std::lock_guard<std::mutex> lock(id_mutex);
      CHECK(call_id == worker_id && call_id != std::this_thread::get_id());
    }
    CHECK(steady);
    for (int i = 0; i < 20; ++i) t.call([](Console&) {});  // many quick calls: no deadlock
    t.stop();
    CHECK(!t.running());
    const u64 s = t.steps();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_EQ(t.steps(), s);                // stopped means stopped
    std::thread::id inline_id;
    t.call([&](Console&) { inline_id = std::this_thread::get_id(); });
    CHECK(inline_id == std::this_thread::get_id());
  }

  {  // pacing: 20 ms a step -> about 25 steps in half a second
    TestConsole c;
    load(c);
    EmulationThread t(c);
    t.start(20'000'000);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    t.stop();
    CHECK(t.steps() >= 20 && t.steps() <= 30);
    if (t.steps() < 20 || t.steps() > 30) std::fprintf(stderr, "  steps in 0.5 s: %llu\n", (unsigned long long)t.steps());
  }

  {  // display sync: ticks drive the steps; without ticks, its own clock after 1.5 periods
    TestConsole c;
    load(c);
    EmulationThread t(c);
    std::atomic<int> ready{0};
    t.set_frame_ready([&] { ++ready; });
    t.set_display_sync(true);
    t.tick(5);                      // kept before start, but at most 2 wait
    t.start(400'000'000);           // a 400 ms clock: ticks must be much faster
    CHECK(wait_until([&] { return t.steps() >= 3; }, 300));  // the first step + 2 kept ticks
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_EQ(t.steps(), 3);         // no 5: a burst after a stall stays short
    for (int i = 0; i < 10; ++i) {  // one step per tick, at the ticks' pace
      const u64 before = t.steps();
      t.tick();
      CHECK(wait_until([&] { return t.steps() == before + 1; }, 200));
    }
    CHECK_EQ(t.steps(), 13);
    CHECK(wait_until([&] { return ready.load() == 13; }, 200));  // the hook runs once per step (just after the count)
    t.tick(0);                      // nothing
    // No ticks: the clock takes over after 1.5 periods (600 ms), then 400 ms apart.
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    CHECK_EQ(t.steps(), 13);
    CHECK(wait_until([&] { return t.steps() == 14; }, 400));
    t.tick();                       // ticks are back: at once
    CHECK(wait_until([&] { return t.steps() == 15; }, 100));
    t.set_display_sync(false);      // back to the clock; ticks are ignored
    t.tick(2);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK_EQ(t.steps(), 15);
    FrameCopy f;
    CHECK(t.take_frame(f) && f.serial == 15);
  }
  {  // the per-frame hook sees every frame, fast-forward included
    TestConsole c;
    load(c);
    EmulationThread t(c);
    std::atomic<int> frames{0};
    t.set_each_frame([&](Console&) { ++frames; });
    t.set_frames_per_step(4);
    t.start(1'000'000);
    CHECK(wait_until([&] { return t.steps() >= 3; }, 1000));
    t.stop();
    CHECK_EQ(frames.load(), static_cast<int>(t.steps()) * 4);
  }
  {  // a step far longer than a frame is reported, with where the time went
    TestConsole c;
    load(c);
    EmulationThread t(c);
    std::vector<std::string> reports;
    t.set_slow_step([&](const std::string& m) { reports.push_back(m); });
    t.step();
    CHECK(reports.empty());
    t.set_each_frame([](Console&) { std::this_thread::sleep_for(std::chrono::milliseconds(EmulationThread::kSlowStepMs + 20)); });
    t.step();
    CHECK_EQ(reports.size(), 1u);
    CHECK(!reports.empty() && reports[0].find("per-frame hooks (achievements) 1") != std::string::npos);
  }
  return test_exit_code("emu_thread_test");
}
