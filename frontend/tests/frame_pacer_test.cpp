// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <cmath>

#include "common/tests/test_util.h"
#include "frontend/frame_pacer.h"

using namespace emu;
using emu::frontend::FramePacer;

int main(int, char**) {
  // The constant really is the NTSC rate.
  CHECK(std::fabs(1e9 / FramePacer::kNtscFramePeriodNs - 60.0988) < 0.0001);

  const u64 period = FramePacer::kNtscFramePeriodNs;

  // Steady state: frames that take 5 ms of work start exactly one period apart.
  {
    FramePacer p;
    u64 now = 0;
    u64 prev_start = 0;
    bool exact = true;
    for (int i = 0; i < 200; ++i) {
      now += 5'000'000;                 // emulate + present
      now += p.next_wait(now);          // wait for the next deadline
      if (i > 0 && now - prev_start != period) exact = false;
      prev_start = now;
    }
    CHECK(exact);
  }

  // A frame that is too slow is not made worse by waiting.
  {
    FramePacer p;
    u64 now = 0;
    bool never_waits = true;
    for (int i = 0; i < 50; ++i) {
      now += period + 8'000'000;       // every frame takes longer than a period
      const u64 w = p.next_wait(now);
      if (i >= 1 && w != 0) never_waits = false;  // (the very first call hands out one period of credit)
      now += w;
    }
    CHECK(never_waits);
  }

  // A long stall (window drag, sleep) is absorbed: no burst of frames to catch up.
  {
    FramePacer p;
    u64 now = 0;
    for (int i = 0; i < 20; ++i) {
      now += 5'000'000;
      now += p.next_wait(now);
    }
    now += 1'000'000'000;  // one-second hiccup
    CHECK_EQ(p.next_wait(now), 0);
    int zero_waits = 0;
    for (int i = 0; i < 5; ++i) {
      now += 5'000'000;
      const u64 w = p.next_wait(now);
      if (w == 0) ++zero_waits;
      now += w;
    }
    CHECK(zero_waits <= 1);  // back to normal pacing, not 60 frames flat out
  }

  // A short lag (under the limit) is recovered gradually by shortening waits.
  {
    FramePacer p;
    u64 now = 0;
    now += 5'000'000;
    now += p.next_wait(now);
    now += period + 5'000'000;           // one frame takes a period too long
    CHECK_EQ(p.next_wait(now), 0);       // late: no wait
    now += 5'000'000;
    const u64 w = p.next_wait(now);      // next frame: only part of the period is waited
    CHECK(w < period - 5'000'000);
  }

  // reset() forgets the schedule (used when a new game is loaded).
  {
    FramePacer p;
    p.next_wait(0);
    p.reset();
    CHECK_EQ(p.next_wait(777), period);
  }
  return test_exit_code("frame_pacer_test");
}
