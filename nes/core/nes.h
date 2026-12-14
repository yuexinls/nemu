// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <memory>
#include <vector>

#include "common/console.h"
#include "nes/core/bus.h"
#include "nes/core/cartridge.h"
#include "nes/core/cpu.h"
#include "nes/core/mapper.h"

namespace emu::nes {

// Controller bit layout for Console::set_input (same order as the shift
// register delivers them): 0=A 1=B 2=Select 3=Start 4=Up 5=Down 6=Left 7=Right.
class Nes final : public Console {
 public:
  static constexpr int kWidth = 256;
  static constexpr int kHeight = 240;

  Nes();

  const char* name() const override { return "NES"; }
  bool load(const u8* data, size_t size, std::string& error) override;
  void reset() override;
  void run_frame() override;
  VideoFrame video() const override { return {bus_.ppu().framebuffer(), kWidth, kHeight}; }
  int audio_sample_rate() const override { return Apu::kOutputHz; }
  size_t drain_audio(s16* dst, size_t max_frames) override { return bus_.apu().drain_audio(dst, max_frames); }
  void set_audio_rate_scale(double scale) override { bus_.apu().set_audio_rate_scale(scale); }
  void set_input(int port, u32 buttons) override { bus_.set_buttons(port, buttons); }
  void save_state(std::vector<u8>& out) override;
  bool load_state(const std::vector<u8>& in) override;
  std::vector<u8> save_ram() const override;
  bool load_save_ram(const std::vector<u8>& data) override;

  // Hardware-revision switches; take effect at the next load().
  MapperOptions& options() { return options_; }

  // Direct access for tests and the debugger.
  Cpu& cpu() { return cpu_; }
  const Cpu& cpu() const { return cpu_; }
  Bus& bus() { return bus_; }
  const Bus& bus() const { return bus_; }
  bool loaded() const { return cart_ != nullptr; }

 private:
  bool restore(const std::vector<u8>& in);

  MapperOptions options_;
  Bus bus_;
  Cpu cpu_;
  std::unique_ptr<Cartridge> cart_;
};

}  // namespace emu::nes
