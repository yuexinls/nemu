// Copyright (c) 2026 Nukora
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

// Standard controller bits, in the order the shift register delivers them;
// also the order of the controller's inputs in ports().
namespace button {
constexpr u32 A = 1, B = 2, Select = 4, Start = 8, Up = 16, Down = 32, Left = 64, Right = 128;
}

class Nes final : public Console {
 public:
  static constexpr int kWidth = 256;
  static constexpr int kHeight = 240;
  // 1789772.727 CPU cycles per second over 29780.5 cycles per frame.
  static constexpr double kFrameRate = Apu::kCpuHz / 29780.5;

  Nes();

  const SystemInfo& system() const override;
  bool load(const u8* data, size_t size, std::string& error) override;
  bool loaded() const override { return cart_ != nullptr; }
  void reset() override;
  void run_frame() override;
  double frame_rate() const override { return kFrameRate; }
  VideoFrame video() const override {
    return {bus_.ppu().framebuffer(), kWidth, kHeight, kWidth, kWidth, kHeight};
  }
  int audio_sample_rate() const override { return Apu::kOutputHz; }
  size_t drain_audio(s16* dst, size_t max_frames) override { return bus_.apu().drain_audio(dst, max_frames); }
  void set_audio_rate_scale(double scale) override { bus_.apu().set_audio_rate_scale(scale); }
  std::vector<PortDesc> ports() const override;
  void set_input(int port, const InputState& state) override;
  void save_state(std::vector<u8>& out) override;
  bool load_state(const std::vector<u8>& in) override;
  // "ram" (2 KB, $0000), and "prg_ram" ($6000; persistent as "<game>.sav" on
  // battery-backed boards) when the cartridge has any.
  std::vector<MemoryRegion> memory_regions() override;
  bool set_read_patches(const std::vector<ReadPatch>& patches) override {
    bus_.set_read_patches(patches);
    return true;
  }
  // "mmc3_irq": which MMC3 revision's IRQ counter to emulate (next load).
  std::vector<OptionDesc> options() const override;
  bool set_option(const std::string& id, int choice) override;

  // NES-specific shortcuts for tests and tools.
  void set_buttons(int port, u32 mask) { bus_.set_buttons(port, mask); }  // button:: bits
  MapperOptions& mapper_options() { return options_; }  // take effect at the next load()

  // Direct access for tests and the debugger.
  Cpu& cpu() { return cpu_; }
  const Cpu& cpu() const { return cpu_; }
  Bus& bus() { return bus_; }
  const Bus& bus() const { return bus_; }

 private:
  bool restore(const std::vector<u8>& in);

  MapperOptions options_;
  Bus bus_;
  Cpu cpu_;
  std::unique_ptr<Cartridge> cart_;
};

}  // namespace emu::nes
