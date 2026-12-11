#pragma once
#include <memory>
#include <vector>

#include "common/console.h"
#include "nes/core/bus.h"
#include "nes/core/cartridge.h"
#include "nes/core/cpu.h"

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
  VideoFrame video() const override { return {framebuffer_.data(), kWidth, kHeight}; }
  int audio_sample_rate() const override { return 48000; }
  size_t drain_audio(s16*, size_t) override { return 0; }  // Milestone 8
  void set_input(int port, u32 buttons) override { bus_.set_buttons(port, buttons); }
  void save_state(std::vector<u8>& out) override;
  bool load_state(const std::vector<u8>& in) override;

  // Direct access for tests and the debugger.
  Cpu& cpu() { return cpu_; }
  const Cpu& cpu() const { return cpu_; }
  Bus& bus() { return bus_; }
  const Bus& bus() const { return bus_; }
  bool loaded() const { return cart_ != nullptr; }

 private:
  bool restore(const std::vector<u8>& in);

  Bus bus_;
  Cpu cpu_;
  std::unique_ptr<Cartridge> cart_;
  std::vector<u32> framebuffer_;
};

}  // namespace emu::nes
