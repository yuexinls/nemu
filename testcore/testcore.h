// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// A made-up console that exists to keep the Console interface honest. It is
// deliberately unlike the NES wherever the interface has to be general:
//   50 frames per second, sound at 44.1 kHz, 320x240 or 640x480 shown at the
//   same 320x240 (or alternating every second), an analog stick on port 1, a
//   port 2 that can hold a digital pad or nothing, two battery-backed memories
//   ("sav" and "eep") and a plain work RAM, and an option.
// Game files: "NUKOTEST" + version byte (1) + 7 reserved bytes, then any data
// (it seeds the background pattern). Extension ".ntest".
//
// What it does: a cursor moves with the stick (or the D-pad standing in for
// it); Fire counts presses into the "sav" memory and stamps the frame number
// into "eep"; the tone's pitch follows the cursor's x.
#include <array>
#include <vector>

#include "common/archive.h"
#include "common/console.h"

namespace emu::testcore {

class TestConsole final : public Console {
 public:
  static constexpr double kFrameRate = 50.0;
  static constexpr int kSampleRate = 44100;
  static constexpr int kWidth = 320, kHeight = 240;
  static constexpr size_t kSavSize = 2048, kEepSize = 512, kWramSize = 4096;
  enum Resolution { Normal = 0, HiRes = 1, Alternating = 2 };

  TestConsole();

  const SystemInfo& system() const override;
  bool load(const u8* data, size_t size, std::string& error) override;
  bool loaded() const override { return loaded_; }
  void reset() override;
  void run_frame() override;
  double frame_rate() const override { return kFrameRate; }
  VideoFrame video() const override;
  int audio_sample_rate() const override { return kSampleRate; }
  size_t drain_audio(s16* dst, size_t max_frames) override;
  void set_audio_rate_scale(double scale) override { rate_scale_ = scale; }
  std::vector<PortDesc> ports() const override;
  bool plug(int port, int device) override;
  int plugged(int port) const override;
  void set_input(int port, const InputState& state) override;
  void save_state(std::vector<u8>& out) override;
  bool load_state(const std::vector<u8>& in) override;
  std::vector<MemoryRegion> memory_regions() override;
  std::vector<OptionDesc> options() const override;
  bool set_option(const std::string& id, int choice) override;

  // For tests.
  int cursor_x() const { return cursor_x_; }
  int cursor_y() const { return cursor_y_; }
  u32 frame_count() const { return frame_; }
  bool hires() const { return hires_now(); }

 private:
  bool hires_now() const { return resolution_ == HiRes || (resolution_ == Alternating && (frame_ / 50) % 2 == 1); }
  void render();
  void serialize(Archive& ar);

  bool loaded_ = false;
  std::vector<u8> rom_;
  // machine state (saved in states)
  u32 frame_ = 0;
  int cursor_x_ = kWidth / 2, cursor_y_ = kHeight / 2;
  bool fire_was_down_ = false;
  double phase_ = 0;
  std::array<u8, kSavSize> sav_{};
  std::array<u8, kEepSize> eep_{};
  std::array<u8, kWramSize> wram_{};
  // inputs and settings (not machine state)
  std::array<InputState, 2> input_{};
  std::array<int, 2> plugged_{0, 0};
  int resolution_ = Normal;
  double rate_scale_ = 1.0;
  double sample_debt_ = 0;
  std::vector<s16> audio_;
  std::vector<u32> pixels_;
};

}  // namespace emu::testcore
