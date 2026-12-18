// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Turns a console's native-rate mono signal (one sample per CPU cycle for the
// NES: ~1.79 MHz) into 16-bit stereo at the host's output rate.
//
// Two stages, cheap enough to run on every input sample:
//   1. box averaging into an intermediate rate of kOversample x the output rate.
//      The boxes have fractional edges, so any rate ratio works, and the ratio
//      can be nudged at run time (set_rate_scale) for audio/video sync.
//   2. a windowed-sinc FIR low-pass (cutoff ~0.45 x output rate) that keeps one
//      sample in kOversample. The box filter alone lets too much above the
//      output Nyquist frequency fold back as audible aliasing.
// Console-agnostic: future cores use it too.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "common/types.h"

namespace emu {

class Resampler {
 public:
  static constexpr int kOversample = 4;
  static constexpr int kTaps = 64;  // FIR length, at the intermediate rate
  static constexpr size_t kMaxBufferedFrames = 1 << 16;  // ~1.4 s at 48 kHz; older audio is dropped

  Resampler() { configure(1.0, 1.0); }

  void configure(double input_rate, double output_rate) {
    input_rate_ = input_rate;
    output_rate_ = output_rate;
    scale_ = 1.0;
    update_bin();
    bin_left_ = bin_size_;
    acc_ = 0;
    history_.fill(0);
    head_ = 0;
    phase_ = 0;
    out_.clear();
    // Blackman-windowed sinc, cutoff 0.45 x output rate, unity gain at DC.
    const double fc = 0.45 / kOversample;  // in cycles per intermediate sample
    double sum = 0;
    for (int i = 0; i < kTaps; ++i) {
      const double x = i - (kTaps - 1) / 2.0;
      const double sinc = x == 0 ? 2 * fc : std::sin(2 * kPi * fc * x) / (kPi * x);
      const double w = 0.42 - 0.5 * std::cos(2 * kPi * i / (kTaps - 1)) + 0.08 * std::cos(4 * kPi * i / (kTaps - 1));
      taps_[i] = sinc * w;
      sum += taps_[i];
    }
    for (double& t : taps_) t /= sum;
  }

  // >1 produces more output samples per input second (the host is draining
  // faster than we produce). Callers keep it within a fraction of a percent.
  void set_rate_scale(double scale) {
    scale_ = scale;
    update_bin();
  }
  double rate_scale() const { return scale_; }
  double output_rate() const { return output_rate_; }

  // One input sample, nominally in [-1, 1].
  void push(double x) {
    double w = 1.0;
    while (w > 0) {
      const double take = std::min(w, bin_left_);
      acc_ += x * take;
      bin_left_ -= take;
      w -= take;
      if (bin_left_ <= 1e-9) {
        intermediate(acc_ / bin_size_);
        acc_ = 0;
        bin_left_ += bin_size_;
      }
    }
  }

  size_t available() const { return out_.size() / 2; }

  // Moves up to `max_frames` stereo frames (interleaved L, R) into `dst`.
  size_t read(s16* dst, size_t max_frames) {
    const size_t n = std::min(max_frames, available());
    std::copy(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(2 * n), dst);
    out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(2 * n));
    return n;
  }

 private:
  static constexpr double kPi = 3.14159265358979323846;

  void update_bin() { bin_size_ = input_rate_ / (output_rate_ * kOversample * scale_); }

  void intermediate(double x) {
    history_[head_] = x;
    head_ = (head_ + 1) % kTaps;
    if (++phase_ < kOversample) return;
    phase_ = 0;
    double y = 0;
    for (int i = 0; i < kTaps; ++i) y += taps_[i] * history_[(head_ + i) % kTaps];
    const s16 s = static_cast<s16>(std::lround(std::clamp(y, -1.0, 1.0) * 32767.0));
    if (out_.size() >= 2 * kMaxBufferedFrames) out_.erase(out_.begin(), out_.begin() + 2 * 4096);
    out_.push_back(s);
    out_.push_back(s);
  }

  double input_rate_ = 1, output_rate_ = 1, scale_ = 1;
  double bin_size_ = 1, bin_left_ = 1, acc_ = 0;
  std::array<double, kTaps> taps_{};
  std::array<double, kTaps> history_{};
  int head_ = 0;
  int phase_ = 0;
  std::vector<s16> out_;
};

}  // namespace emu
