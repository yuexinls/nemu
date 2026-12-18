// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/types.h"

namespace emu::frontend {

// Decides how long to wait after each frame so that frames come out at a
// steady rate. Pure arithmetic: the caller supplies the clock, so it is trivial
// to test.
class FramePacer {
 public:
  // NTSC NES: 1789772.727 CPU cycles/s over 29780.5 cycles/frame = 60.0988 Hz.
  static constexpr u64 kNtscFramePeriodNs = 16639263;  // exactly 16639263.49 (was 16639267 before M10)
  // If the program falls this many frames behind (window dragged, debugger,
  // laptop sleep) it does not try to catch up by running flat out.
  static constexpr u64 kMaxLagFrames = 3;

  explicit FramePacer(u64 period_ns = kNtscFramePeriodNs) : period_(period_ns) {}

  void reset() { started_ = false; }

  // Call once per frame, right after the frame has been produced. Returns how
  // many nanoseconds to wait before starting the next one (0 if running late).
  u64 next_wait(u64 now) {
    if (!started_) {
      started_ = true;
      deadline_ = now;
    }
    deadline_ += period_;
    if (deadline_ > now) return deadline_ - now;
    if (now - deadline_ > kMaxLagFrames * period_) deadline_ = now;
    return 0;
  }

 private:
  u64 period_;
  u64 deadline_ = 0;
  bool started_ = false;
};

}  // namespace emu::frontend
