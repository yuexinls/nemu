// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "testcore/testcore.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace emu::testcore {

namespace {
constexpr char kMagic[8] = {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T'};
constexpr u32 kStateMagic = 0x54534554;  // "TEST"
constexpr u32 kStateVersion = 1;
enum PadInput { Fire = 0, StickX = 1, StickY = 2 };
}  // namespace

TestConsole::TestConsole() : pixels_(static_cast<size_t>(2 * kWidth) * (2 * kHeight)) {}

const SystemInfo& TestConsole::system() const {
  static const SystemInfo info{"test", "Nukora test console", {"ntest"}, 1.0};
  return info;
}

bool TestConsole::load(const u8* data, size_t size, std::string& error) {
  if (size < 16 || std::memcmp(data, kMagic, 8) != 0) {
    error = "not a test-console file (no NUKOTEST signature)";
    return false;
  }
  if (data[8] != 1) {
    error = "test-console file version " + std::to_string(data[8]) + " is not supported";
    return false;
  }
  rom_.assign(data + 16, data + size);
  loaded_ = true;
  sav_.fill(0);
  eep_.fill(0);
  reset();
  return true;
}

void TestConsole::reset() {
  frame_ = 0;
  cursor_x_ = kWidth / 2;
  cursor_y_ = kHeight / 2;
  fire_was_down_ = false;
  phase_ = 0;
  wram_.fill(0);
  audio_.clear();
  sample_debt_ = 0;
  render();
}

std::vector<PortDesc> TestConsole::ports() const {
  const DeviceDesc analog{"test_analog",
                          "Analog pad",
                          {{"Fire", false, {Role::A}}, {"Stick X", true, {Role::StickX}}, {"Stick Y", true, {Role::StickY}}}};
  const DeviceDesc digital{"test_digital", "Digital pad", {{"Fire", false, {Role::A}}, {"Left", false, {Role::Left}}}};
  const DeviceDesc none{"none", "Nothing", {}};
  return {{"Port 1", {analog}}, {"Port 2", {digital, none}}};
}

bool TestConsole::plug(int port, int device) {
  const auto p = ports();
  if (port < 0 || port >= static_cast<int>(p.size())) return false;
  if (device < 0 || device >= static_cast<int>(p[static_cast<size_t>(port)].devices.size())) return false;
  plugged_[static_cast<size_t>(port)] = device;
  input_[static_cast<size_t>(port)] = InputState{};
  return true;
}

int TestConsole::plugged(int port) const {
  return port >= 0 && port < 2 ? plugged_[static_cast<size_t>(port)] : 0;
}

void TestConsole::set_input(int port, const InputState& state) {
  if (port >= 0 && port < 2) input_[static_cast<size_t>(port)] = state;
}

void TestConsole::run_frame() {
  if (!loaded_) return;
  const InputState& in = input_[0];
  cursor_x_ = std::clamp(cursor_x_ + in.values[StickX] / 4096, 0, kWidth - 8);
  cursor_y_ = std::clamp(cursor_y_ + in.values[StickY] / 4096, 0, kHeight - 8);
  const bool fire = in.button(Fire);
  if (fire && !fire_was_down_) {
    // presses counted (little-endian u16) in the battery RAM; the frame of the last press in the EEPROM
    const u16 presses = static_cast<u16>(sav_[0] | (sav_[1] << 8)) + 1;
    sav_[0] = static_cast<u8>(presses);
    sav_[1] = static_cast<u8>(presses >> 8);
    for (int i = 0; i < 4; ++i) eep_[static_cast<size_t>(i)] = static_cast<u8>(frame_ >> (8 * i));
  }
  fire_was_down_ = fire;
  ++frame_;
  for (int i = 0; i < 4; ++i) wram_[static_cast<size_t>(i)] = static_cast<u8>(frame_ >> (8 * i));

  // 882 samples a frame at 44.1 kHz / 50 Hz, stretched by the rate scale.
  sample_debt_ += kSampleRate / kFrameRate * rate_scale_;
  const int n = static_cast<int>(sample_debt_);
  sample_debt_ -= n;
  const double freq = 220.0 + 2.0 * cursor_x_;
  for (int i = 0; i < n; ++i) {
    const s16 v = static_cast<s16>(std::lround(8000 * std::sin(phase_)));
    phase_ += 2 * 3.14159265358979323846 * freq / kSampleRate;
    audio_.push_back(v);
    audio_.push_back(v);
  }
  if (phase_ > 1e6) phase_ = std::fmod(phase_, 2 * 3.14159265358979323846);
  // Keep at most 2 seconds (stereo: 2 values a frame) when nobody drains it.
  constexpr size_t kMaxValues = 2 * 2 * static_cast<size_t>(kSampleRate);
  if (audio_.size() > kMaxValues) audio_.erase(audio_.begin(), audio_.end() - static_cast<std::ptrdiff_t>(kMaxValues));
  render();
}

size_t TestConsole::drain_audio(s16* dst, size_t max_frames) {
  const size_t n = std::min(max_frames, audio_.size() / 2);
  std::copy(audio_.begin(), audio_.begin() + static_cast<std::ptrdiff_t>(2 * n), dst);
  audio_.erase(audio_.begin(), audio_.begin() + static_cast<std::ptrdiff_t>(2 * n));
  return n;
}

void TestConsole::render() {
  const bool hi = hires_now();
  const int s = hi ? 2 : 1, w = kWidth * s, h = kHeight * s;
  const u8 seed = rom_.empty() ? 0 : rom_[frame_ % rom_.size()];
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const bool cursor = x / s >= cursor_x_ && x / s < cursor_x_ + 8 && y / s >= cursor_y_ && y / s < cursor_y_ + 8;
      pixels_[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
          cursor ? 0xFFFFFFu : (static_cast<u32>((x + frame_) & 0xFF) << 16) | (static_cast<u32>(y & 0xFF) << 8) | seed;
    }
}

VideoFrame TestConsole::video() const {
  const int s = hires_now() ? 2 : 1;
  return {pixels_.data(), kWidth * s, kHeight * s, kWidth * s, kWidth, kHeight};
}

std::vector<MemoryRegion> TestConsole::memory_regions() {
  return {{"wram", "Work RAM", wram_.data(), wram_.size(), false, "", true, 0x0000},
          {"sram", "Battery RAM", sav_.data(), sav_.size(), true, "sav", true, 0x6000},
          {"eeprom", "EEPROM", eep_.data(), eep_.size(), true, "eep", false, 0}};
}

std::vector<OptionDesc> TestConsole::options() const {
  return {{"resolution", "Resolution", {"Normal (320x240)", "Hi-res (640x480)", "Alternating every second"}, resolution_, false}};
}

bool TestConsole::set_option(const std::string& id, int choice) {
  if (id != "resolution" || choice < 0 || choice > 2) return false;
  resolution_ = choice;
  render();
  return true;
}

void TestConsole::serialize(Archive& ar) {
  ar.io(frame_);
  s32 x = cursor_x_, y = cursor_y_;
  ar.io(x);
  ar.io(y);
  cursor_x_ = x;
  cursor_y_ = y;
  ar.io(fire_was_down_);
  ar.io(phase_);
  ar.io(sav_);
  ar.io(eep_);
  ar.io(wram_);
}

void TestConsole::save_state(std::vector<u8>& out) {
  out.clear();
  if (!loaded_) return;
  Archive ar(out, Archive::Mode::Save);
  u32 magic = kStateMagic, version = kStateVersion;
  ar.io(magic);
  ar.io(version);
  serialize(ar);
}

bool TestConsole::load_state(const std::vector<u8>& in) {
  if (!loaded_) return false;
  std::vector<u8> copy = in, backup;
  save_state(backup);
  Archive ar(copy, Archive::Mode::Load);
  u32 magic = 0, version = 0;
  ar.io(magic);
  ar.io(version);
  if (ar.ok() && magic == kStateMagic && version == kStateVersion) {
    serialize(ar);
    if (ar.ok() && ar.remaining() == 0) {
      render();
      return true;
    }
  }
  Archive restore(backup, Archive::Mode::Load);  // a failed load must not leave a half-restored machine
  restore.io(magic);
  restore.io(version);
  serialize(restore);
  render();
  return false;
}

}  // namespace emu::testcore
