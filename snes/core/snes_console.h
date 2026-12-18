// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <memory>
#include <optional>
#include <vector>

#include "common/console.h"
#include "common/stereo_resampler.h"
#include "snes/core/snes.h"

namespace emu::snes {

// Controller bits as JOY1 reads them (bit 15 first).
namespace button {
constexpr u16 B = 0x8000, Y = 0x4000, Select = 0x2000, Start = 0x1000, Up = 0x0800, Down = 0x0400,
              Left = 0x0200, Right = 0x0100, A = 0x0080, X = 0x0040, L = 0x0020, R = 0x0010;
}

// The SNES as frontends see it (common/console.h): the picture at 256 or 512
// x 224/239 (448/478 interlaced), shown at 256 x 224/239 display units with
// 8:7 pixels; sound from the DSP's 32040 Hz resampled to 48 kHz; two
// standard controllers; battery RAM as "<game>.srm"; save states; cheats.
class SnesConsole final : public Console {
 public:
  static constexpr int kOutputHz = 48000;

  SnesConsole();

  const SystemInfo& system() const override;
  bool load(const u8* data, size_t size, std::string& error) override;
  bool loaded() const override { return loaded_; }
  void reset() override;
  void run_frame() override;
  double frame_rate() const override;
  VideoFrame video() const override;
  int audio_sample_rate() const override { return kOutputHz; }
  size_t drain_audio(s16* dst, size_t max_frames) override { return resampler_.read(dst, max_frames); }
  void set_audio_rate_scale(double scale) override { resampler_.set_rate_scale(scale); }
  std::vector<PortDesc> ports() const override;
  void set_input(int port, const InputState& state) override;
  void save_state(std::vector<u8>& out) override;
  bool load_state(const std::vector<u8>& in) override;
  // "wram" (128 KiB, $7E0000) and "sram" (the cartridge's RAM, persistent as
  // "<game>.srm" when the header says it has a battery).
  std::vector<MemoryRegion> memory_regions() override;
  bool set_read_patches(const std::vector<ReadPatch>& patches) override;
  // "region": Auto (the header's), NTSC or PAL; next load.
  std::vector<OptionDesc> options() const override;
  bool set_option(const std::string& id, int choice) override;
  void set_firmware_dir(const std::string& dir) override { firmware_dir_ = dir; }
  void set_clock_time(s64 local_seconds) override {
    clock_time_ = local_seconds;
    fixed_clock_ = true;
  }
  void clear_clock_time() override { fixed_clock_ = false; }

  Snes& snes() { return *snes_; }

 private:
  bool restore(const std::vector<u8>& in);

  std::unique_ptr<Snes> snes_;
  bool loaded_ = false;
  u32 rom_hash_ = 0;
  int region_choice_ = 0;  // 0 auto, 1 NTSC, 2 PAL
  std::string firmware_dir_;
  s64 clock_time_ = 0;  // set_clock_time()'s, used instead of the host's time
  bool fixed_clock_ = false;
  StereoResampler resampler_;
};

}  // namespace emu::snes
