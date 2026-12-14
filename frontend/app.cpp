// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/app.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "frontend/bmp.h"

namespace emu::frontend {

namespace fs = std::filesystem;

namespace {

constexpr u64 kMessageNs = 2'000'000'000;
constexpr u64 kFpsWindowNs = 500'000'000;

bool read_file(const std::string& path, std::vector<u8>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

bool write_file(const std::string& path, const std::vector<u8>& data) {
  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(f);
}

}  // namespace

App::App(Platform& platform, Console& console, Options options)
    : platform_(platform), console_(console), options_(std::move(options)) {
  muted_ = options_.mute;
  const int rate = console_.audio_sample_rate();
  audio_open_ = rate > 0 && platform_.open_audio(rate);
  audio_target_ = static_cast<size_t>(rate * kAudioTargetSeconds);
  audio_buf_.resize(2 * 4096);
}

App::~App() { flush_save_ram(); }

bool App::load_rom(const std::string& path) {
  flush_save_ram();  // the current game's, before it is replaced
  std::vector<u8> data;
  if (!read_file(path, data)) {
    platform_.show_error("Cannot open '" + path + "'.");
    return false;
  }
  std::string error;
  if (!console_.load(data.data(), data.size(), error)) {
    platform_.show_error("Cannot load '" + fs::path(path).filename().string() + "': " + error);
    return false;
  }
  rom_path_ = path;
  paused_ = false;
  input_.clear_all();
  pacer_.reset();
  frames_since_ram_check_ = 0;
  while (console_.drain_audio(audio_buf_.data(), 4096) > 0) {
  }
  platform_.clear_audio();
  notify("Loaded " + fs::path(path).filename().string());

  saved_ram_.clear();
  if (!console_.save_ram().empty()) {
    std::vector<u8> sav;
    if (read_file(save_ram_path(), sav) && !console_.load_save_ram(sav))
      notify("Ignored " + fs::path(save_ram_path()).filename().string() + ": wrong size");
    saved_ram_ = console_.save_ram();
  }
  return true;
}

std::string App::save_ram_path() const { return data_path(fs::path(rom_path_).stem().string() + ".sav"); }

void App::flush_save_ram() {
  if (!has_rom()) return;
  std::vector<u8> ram = console_.save_ram();
  if (ram.empty() || ram == saved_ram_) return;
  // Write a temporary file and rename it over the old one, so a crash or a full
  // disk mid-write cannot destroy the existing save.
  const std::string path = save_ram_path(), tmp = path + ".tmp";
  std::error_code ec;
  if (!write_file(tmp, ram) || (fs::rename(tmp, path, ec), ec)) {
    fs::remove(tmp, ec);
    notify("Could not write " + fs::path(path).filename().string());
  }
  saved_ram_ = std::move(ram);  // also after a failure: retry at the next change, do not nag every second
}

std::string App::data_path(const std::string& file_name) const {
  const fs::path rom(rom_path_);
  const fs::path dir = options_.data_dir.empty() ? rom.parent_path() : fs::path(options_.data_dir);
  return (dir / file_name).string();
}

std::string App::state_path(int slot) const {
  return data_path(fs::path(rom_path_).stem().string() + ".state" + std::to_string(slot));
}

void App::notify(const std::string& message) {
  message_ = message;
  message_until_ns_ = platform_.now_ns() + kMessageNs;
}

void App::save_state() {
  if (!has_rom()) return notify("No game loaded");
  std::vector<u8> data;
  console_.save_state(data);
  if (data.empty() || !write_file(state_path(slot_), data))
    return notify("Could not save state to slot " + std::to_string(slot_));
  notify("State saved (slot " + std::to_string(slot_) + ")");
}

void App::load_state() {
  if (!has_rom()) return notify("No game loaded");
  std::vector<u8> data;
  if (!read_file(state_path(slot_), data)) return notify("Slot " + std::to_string(slot_) + " is empty");
  if (!console_.load_state(data)) return notify("Could not load slot " + std::to_string(slot_) + " (wrong game?)");
  notify("State loaded (slot " + std::to_string(slot_) + ")");
}

void App::screenshot() {
  if (!has_rom()) return notify("No game loaded");
  const VideoFrame v = console_.video();
  const std::string stem = fs::path(rom_path_).stem().string();
  for (int n = 1; n < 10000; ++n) {
    char name[32];
    std::snprintf(name, sizeof name, "_%03d.bmp", n);
    const std::string path = data_path(stem + name);
    if (fs::exists(path)) continue;
    notify(write_bmp(path, v.pixels, v.width, v.height) ? "Saved " + fs::path(path).filename().string()
                                                         : "Could not save screenshot");
    return;
  }
}

void App::hotkey(Key k) {
  switch (k) {
    case Key::Escape: quit_ = true; break;
    case Key::P:
      paused_ = !paused_;
      notify(paused_ ? "Paused" : "Resumed");
      break;
    case Key::M:
      muted_ = !muted_;
      if (muted_) platform_.clear_audio();
      notify(muted_ ? "Sound off" : audio_open_ ? "Sound on" : "Sound on (no audio device)");
      break;
    case Key::R:
      if (!has_rom()) return notify("No game loaded");
      console_.reset();
      notify("Reset");
      break;
    case Key::F5: save_state(); break;
    case Key::F8: load_state(); break;
    case Key::F11: platform_.toggle_fullscreen(); break;
    case Key::F12: screenshot(); break;
    case Key::Num1: slot_ = 1; notify("Slot 1"); break;
    case Key::Num2: slot_ = 2; notify("Slot 2"); break;
    case Key::Num3: slot_ = 3; notify("Slot 3"); break;
    case Key::Num4: slot_ = 4; notify("Slot 4"); break;
    default: break;
  }
}

void App::handle(const Event& e) {
  switch (e.type) {
    case Event::Type::Quit:
      quit_ = true;
      break;
    case Event::Type::KeyDown:
      if (e.key == Key::Tab) fast_forward_ = true;
      hotkey(e.key);
      input_.key(e.key, true);
      break;
    case Event::Type::KeyUp:
      if (e.key == Key::Tab) fast_forward_ = false;
      input_.key(e.key, false);
      break;
    case Event::Type::PadDown:
      input_.pad(e.pad, e.button, true);
      break;
    case Event::Type::PadUp:
      input_.pad(e.pad, e.button, false);
      break;
    case Event::Type::PadAdded:
      notify("Gamepad " + std::to_string(e.pad + 1) + " connected");
      break;
    case Event::Type::PadRemoved:
      input_.clear_pad(e.pad);
      notify("Gamepad " + std::to_string(e.pad + 1) + " disconnected");
      break;
    case Event::Type::DropFile:
      load_rom(e.path);
      break;
    case Event::Type::FocusLost:  // key-up events are lost with the focus: never leave buttons stuck
      input_.clear_all();
      fast_forward_ = false;
      break;
  }
}

void App::update_title(u64 now) {
  // Frames are counted from the first one *after* the window opened, so that k
  // frames span k intervals (counting the opening frame too reads high).
  if (fps_window_start_ == 0) {
    fps_window_start_ = now;
    fps_frames_ = 0;
  } else {
    ++fps_frames_;
  }
  if (now - fps_window_start_ >= kFpsWindowNs) {
    fps_ = fps_frames_ * 1e9 / static_cast<double>(now - fps_window_start_);
    fps_frames_ = 0;
    fps_window_start_ = now;
  }
  std::string title = "Nemu";
  if (has_rom()) title += " - " + fs::path(rom_path_).stem().string();
  else title += " - drop a ROM on the window";
  if (now < message_until_ns_) {
    title += " - " + message_;
  } else {
    if (paused_) title += " [paused]";
    if (fast_forward_) title += " [fast-forward]";
    if (fps_ > 0) {
      char buf[32];
      std::snprintf(buf, sizeof buf, " - %.1f fps", fps_);
      title += buf;
    }
  }
  if (title != last_title_) {
    last_title_ = title;
    platform_.set_title(title);
  }
}

void App::pump_audio() {
  const bool play = audio_open_ && !muted_ && !fast_forward_;
  if (play && platform_.audio_queued() == 0) {  // starved (start, after a pause): prime it
    std::vector<s16> silence(2 * (audio_target_ / 2), 0);
    platform_.queue_audio(silence.data(), audio_target_ / 2);
  }
  for (size_t n; (n = console_.drain_audio(audio_buf_.data(), 4096)) > 0;)
    if (play) platform_.queue_audio(audio_buf_.data(), n);
  if (!play) return;

  size_t queued = platform_.audio_queued();
  if (queued > 4 * audio_target_) {  // far behind (the window was dragged, a breakpoint...): skip ahead
    platform_.clear_audio();
    queued = 0;
  }
  const double error = (static_cast<double>(audio_target_) - static_cast<double>(queued)) /
                       static_cast<double>(audio_target_);
  rate_scale_ = 1.0 + kMaxRateAdjust * std::clamp(error, -1.0, 1.0);
  console_.set_audio_rate_scale(rate_scale_);
}

bool App::step() {
  Event e;
  while (platform_.poll_event(e)) handle(e);
  if (quit_) {
    flush_save_ram();
    return false;
  }

  if (has_rom() && !paused_) {
    for (int port = 0; port < InputMapper::kPorts; ++port) console_.set_input(port, input_.mask(port));
    const int frames = fast_forward_ ? kFastForwardFactor : 1;
    for (int i = 0; i < frames; ++i) console_.run_frame();
    pump_audio();
    frames_since_ram_check_ += frames;
    if (frames_since_ram_check_ >= kSaveRamCheckFrames) {
      frames_since_ram_check_ = 0;
      flush_save_ram();
    }
  }

  const VideoFrame v = console_.video();
  if (v.pixels) platform_.present(v.pixels, v.width, v.height);
  else platform_.present(blank_.data(), 256, 240);

  const u64 now = platform_.now_ns();
  update_title(now);
  if (options_.pace) platform_.sleep_ns(pacer_.next_wait(now));
  return true;
}

}  // namespace emu::frontend
