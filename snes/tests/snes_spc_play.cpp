// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Plays SNES sound headless into a WAV file (32040 Hz stereo, the DSP's own
// rate): an .spc snapshot (the APU alone), or a ROM (the whole console, for
// as long as asked).
//
//   snes_spc_play <file.spc | rom.sfc> [seconds = 30] [out.wav]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "snes/core/snes.h"

using namespace emu;
using namespace emu::snes;

namespace {

void put32(std::vector<u8>& v, u32 x) {
  for (int i = 0; i < 4; ++i) v.push_back(u8(x >> (8 * i)));
}
void put16(std::vector<u8>& v, u16 x) {
  v.push_back(u8(x));
  v.push_back(u8(x >> 8));
}

bool write_wav(const std::string& path, const std::vector<s16>& samples, u32 rate) {
  std::vector<u8> h;
  const u32 bytes = u32(samples.size() * 2);
  h.insert(h.end(), {'R', 'I', 'F', 'F'});
  put32(h, 36 + bytes);
  h.insert(h.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  put32(h, 16);
  put16(h, 1);  // PCM
  put16(h, 2);  // stereo
  put32(h, rate);
  put32(h, rate * 4);
  put16(h, 4);
  put16(h, 16);
  h.insert(h.end(), {'d', 'a', 't', 'a'});
  put32(h, bytes);
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(h.data()), std::streamsize(h.size()));
  for (s16 s : samples) {  // (little-endian on every platform)
    const u8 b[2] = {u8(s), u8(u16(s) >> 8)};
    out.write(reinterpret_cast<const char*>(b), 2);
  }
  return bool(out);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <file.spc | rom.sfc> [seconds = 30] [out.wav]\n", argv[0]);
    return 2;
  }
  const std::string path = argv[1];
  const double seconds = argc > 2 ? std::atof(argv[2]) : 30.0;
  const std::string out = argc > 3 ? argv[3] : path.substr(0, path.rfind('.')) + ".wav";
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::fprintf(stderr, "cannot open %s\n", path.c_str());
    return 2;
  }
  const std::vector<u8> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const u32 rate = u32(Apu::kClockHz / 768 + 0.5);  // 32040
  const size_t wanted = size_t(seconds * rate) * 2;
  std::vector<s16> samples;
  std::string error;

  if (file.size() >= 0x10180 && std::memcmp(file.data(), "SNES-SPC700", 11) == 0) {
    auto apu = std::make_unique<Apu>();
    if (!apu->load_spc(file, error)) {
      std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
      return 2;
    }
    while (samples.size() < wanted) {
      for (int i = 0; i < 1000; ++i) apu->core().step();
      auto& o = apu->dsp().output();
      samples.insert(samples.end(), o.begin(), o.end());
      o.clear();
    }
  } else {
    auto snes = std::make_unique<Snes>();
    if (!snes->load(file, error)) {
      std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
      return 2;
    }
    while (samples.size() < wanted) {
      snes->run_frame();
      const auto& o = snes->apu().dsp().output();
      samples.insert(samples.end(), o.begin(), o.end());
    }
  }
  samples.resize(wanted);
  // A 20 ms fade at the end: music cut off mid-wave ends on a click otherwise
  // (a property of stopping the recording, not of the DSP).
  const size_t fade = std::min<size_t>(samples.size() / 2, rate / 50);
  for (size_t i = 0; i < fade; ++i) {
    const size_t frame = samples.size() / 2 - fade + i;
    for (int ch = 0; ch < 2; ++ch) samples[frame * 2 + ch] = s16(samples[frame * 2 + ch] * int(fade - 1 - i) / int(fade));
  }
  int peak = 0;
  for (s16 s : samples) peak = std::max(peak, s < 0 ? -int(s) : int(s));
  if (!write_wav(out, samples, rate)) {
    std::fprintf(stderr, "cannot write %s\n", out.c_str());
    return 1;
  }
  std::printf("%s: %.1f s at %u Hz -> %s (peak %d)\n", path.c_str(), seconds, rate, out.c_str(), peak);
  return 0;
}
