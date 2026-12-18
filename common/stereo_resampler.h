// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Stereo sample-rate conversion for consoles whose sound chip already makes
// samples (the SNES's DSP: 32040 Hz) rather than a signal per CPU cycle (the
// NES: common/resampler.h).
//
// Band-limited interpolation: each output sample is the input convolved with
// a windowed sinc (Blackman, kHalf taps on each side) placed at the output's
// exact fractional position. The kernel is tabulated at kPhases positions
// between two input samples and interpolated linearly between them. Its
// cutoff is 0.45 x the lower of the two rates, so converting up adds no
// images and converting down no aliasing. The ratio can be nudged at run
// time (set_rate_scale) for audio/video sync.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "common/types.h"

namespace emu {

class StereoResampler {
 public:
  static constexpr int kHalf = 16;     // taps on each side
  static constexpr int kPhases = 256;  // kernel positions tabulated between two samples
  static constexpr size_t kMaxBufferedFrames = 1 << 16;

  StereoResampler() { configure(1.0, 1.0); }

  void configure(double input_rate, double output_rate) {
    input_rate_ = input_rate;
    output_rate_ = output_rate;
    scale_ = 1.0;
    step_ = input_rate_ / output_rate_;
    const double fc = 0.45 * std::min(1.0, output_rate_ / input_rate_);  // cycles per input sample
    table_.assign(static_cast<size_t>((kPhases + 1) * 2 * kHalf), 0.0f);
    for (int p = 0; p <= kPhases; ++p) {
      const double frac = static_cast<double>(p) / kPhases;
      double sum = 0;
      float* row = &table_[static_cast<size_t>(p * 2 * kHalf)];
      for (int j = 0; j < 2 * kHalf; ++j) {
        const double d = (j - kHalf + 1) - frac;  // from the output's position to input sample j
        const double x = 2 * fc * d;
        const double sinc = d == 0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
        const double t = (d / kHalf + 1) / 2;  // window position, 0..1 across the taps
        const double w = t <= 0 || t >= 1 ? 0.0 : 0.42 - 0.5 * std::cos(2 * kPi * t) + 0.08 * std::cos(4 * kPi * t);
        row[j] = static_cast<float>(2 * fc * sinc * w);
        sum += row[j];
      }
      for (int j = 0; j < 2 * kHalf; ++j) row[j] = static_cast<float>(row[j] / sum);  // unity gain
    }
    clear();
  }
  void clear() {
    in_.assign(static_cast<size_t>(2 * (2 * kHalf)), 0.0f);  // silence before the first sample
    pos_ = kHalf - 1;
    out_.clear();
  }

  // >1: more output samples per input second.
  void set_rate_scale(double scale) {
    scale_ = scale;
    step_ = input_rate_ / (output_rate_ * scale_);
  }
  double rate_scale() const { return scale_; }

  // Interleaved stereo frames.
  void push(const s16* frames, size_t n) {
    for (size_t i = 0; i < 2 * n; ++i) in_.push_back(frames[i] / 32768.0f);
    const size_t have = in_.size() / 2;
    // An output at position pos_ needs input up to floor(pos_) + kHalf.
    while (static_cast<size_t>(pos_) + kHalf < have) {
      const size_t base = static_cast<size_t>(pos_);
      const double frac = (pos_ - static_cast<double>(base)) * kPhases;
      const int p = static_cast<int>(frac);
      const float f = static_cast<float>(frac - p);
      const float* a = &table_[static_cast<size_t>(p * 2 * kHalf)];
      const float* b = a + 2 * kHalf;
      const float* x = &in_[2 * (base + 1 - kHalf)];
      float l = 0, r = 0;
      for (int j = 0; j < 2 * kHalf; ++j) {
        const float k = a[j] + (b[j] - a[j]) * f;
        l += k * x[2 * j];
        r += k * x[2 * j + 1];
      }
      put(l);
      put(r);
      pos_ += step_;
    }
    // Keep only the history the next outputs need.
    const size_t keep_from = static_cast<size_t>(pos_) + 1 - kHalf;
    if (keep_from > 4096) {
      in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(2 * keep_from));
      pos_ -= static_cast<double>(keep_from);
    }
    if (out_.size() > 2 * kMaxBufferedFrames) out_.erase(out_.begin(), out_.begin() + 2 * 4096);
  }

  size_t available() const { return out_.size() / 2; }
  size_t read(s16* dst, size_t max_frames) {
    const size_t n = std::min(max_frames, available());
    std::copy(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(2 * n), dst);
    out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(2 * n));
    return n;
  }

 private:
  static constexpr double kPi = 3.14159265358979323846;
  void put(float v) {
    const float c = std::clamp(v * 32768.0f, -32768.0f, 32767.0f);
    out_.push_back(static_cast<s16>(std::lrint(c)));
  }

  double input_rate_ = 1, output_rate_ = 1, scale_ = 1, step_ = 1;
  std::vector<float> table_;
  std::vector<float> in_;  // interleaved history
  double pos_ = 0;         // the next output's position in in_ (frames)
  std::vector<s16> out_;
};

}  // namespace emu
