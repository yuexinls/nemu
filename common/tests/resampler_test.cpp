// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The resampler as a signal path: sample counts, DC gain, pass band, and how
// strongly tones above the output's Nyquist frequency are kept from folding back.
#include <cmath>
#include <vector>

#include "common/resampler.h"
#include "common/tests/test_util.h"

using namespace emu;

namespace {

constexpr double kIn = 1789772.7272727, kOut = 48000, kPi = 3.14159265358979323846;

// Feeds `seconds` of a sine (or DC if freq == 0) and returns the left channel.
std::vector<double> run(double freq, double amplitude, double seconds, double scale = 1.0) {
  Resampler r;
  r.configure(kIn, kOut);
  r.set_rate_scale(scale);
  std::vector<double> out;
  std::vector<s16> buf(2 * 4096);
  const long n = static_cast<long>(seconds * kIn);
  for (long i = 0; i < n; ++i) {
    r.push(freq == 0 ? amplitude : amplitude * std::sin(2 * kPi * freq * i / kIn));
    if ((i & 0xFFFF) == 0 || i == n - 1) {
      size_t got;
      while ((got = r.read(buf.data(), 4096)) > 0)
        for (size_t k = 0; k < got; ++k) {
          CHECK_EQ(buf[2 * k], buf[2 * k + 1]);  // mono duplicated to both channels
          out.push_back(buf[2 * k] / 32767.0);
        }
    }
  }
  return out;
}

// Amplitude of the `freq` component (Goertzel), skipping the filter's warm-up.
double amplitude_at(const std::vector<double>& x, double freq) {
  const size_t start = 256;
  const double w = 2 * kPi * freq / kOut, c = 2 * std::cos(w);
  double s1 = 0, s2 = 0;
  for (size_t i = start; i < x.size(); ++i) {
    const double s0 = x[i] + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  const double power = s1 * s1 + s2 * s2 - c * s1 * s2;
  return 2 * std::sqrt(std::max(power, 0.0)) / static_cast<double>(x.size() - start);
}

}  // namespace

int main(int, char**) {
  {  // one second in -> 48000 frames out; the rate scale stretches that
    const auto a = run(0, 0.0, 1.0);
    CHECK(std::abs(static_cast<double>(a.size()) - 48000) <= 2);
    const auto b = run(0, 0.0, 1.0, 1.005);
    CHECK(std::abs(static_cast<double>(b.size()) - 48240) <= 2);
  }
  {  // DC passes at unity gain
    const auto a = run(0, 0.5, 0.05);
    CHECK(std::abs(a.back() - 0.5) < 0.001);
  }
  {  // pass band: 1 kHz and 15 kHz keep their amplitude
    CHECK(std::abs(amplitude_at(run(1000, 0.5, 0.25), 1000) - 0.5) < 0.01);
    CHECK(std::abs(amplitude_at(run(15000, 0.5, 0.25), 15000) - 0.5) < 0.02);
  }
  {  // stop band: a 37 kHz tone would alias to 11 kHz; it must arrive at least 60 dB down
    const auto a = run(37000, 0.5, 0.25);
    CHECK(amplitude_at(a, 11000) < 0.5e-3);
    // and so must a 60 kHz one (folds to 12 kHz)
    CHECK(amplitude_at(run(60000, 0.5, 0.25), 12000) < 0.5e-3);
  }
  {  // full scale is clamped, not wrapped
    const auto a = run(0, 3.0, 0.01);
    CHECK_EQ(a.back(), 1.0);
  }
  return test_exit_code("resampler_test");
}
