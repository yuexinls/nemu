// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The interface every console core exposes to frontends and test harnesses.
// Keeping it identical across consoles means one frontend, one regression
// runner and one save-state mechanism serve the whole series.
#include <string>
#include <vector>

#include "common/types.h"

namespace emu {

struct VideoFrame {
  const u32* pixels = nullptr;  // 0x00RRGGBB, row-major, no padding
  int width = 0;
  int height = 0;
};

class Console {
 public:
  virtual ~Console() = default;

  virtual const char* name() const = 0;

  // Parses the image and power-cycles the machine. On failure returns false
  // and fills `error`.
  virtual bool load(const u8* data, size_t size, std::string& error) = 0;
  virtual void reset() = 0;  // soft reset (the console's reset button)

  virtual void run_frame() = 0;
  virtual VideoFrame video() const = 0;

  // Interleaved stereo s16. `max_frames` counts stereo pairs. The console keeps
  // producing while it runs; samples not drained are eventually dropped.
  virtual int audio_sample_rate() const = 0;
  virtual size_t drain_audio(s16* dst, size_t max_frames) = 0;
  // Audio/video sync: >1 makes the console produce slightly more samples per
  // emulated second (frontends keep this within about +-0.5%).
  virtual void set_audio_rate_scale(double scale) { (void)scale; }

  // Bitmask whose bit layout is documented per console.
  virtual void set_input(int port, u32 buttons) = 0;

  virtual void save_state(std::vector<u8>& out) = 0;
  virtual bool load_state(const std::vector<u8>& in) = 0;

  // Battery-backed cartridge memory: the game's own save file, which the
  // frontend keeps on disk between sessions. Empty if the cartridge has none.
  virtual std::vector<u8> save_ram() const { return {}; }
  // Restores it from a kept file. A file shorter than the memory fills its
  // start (the rest is left as is); false if there is no such memory or the
  // file is larger than it (probably a different game's).
  virtual bool load_save_ram(const std::vector<u8>& data) {
    (void)data;
    return false;
  }
};

}  // namespace emu
