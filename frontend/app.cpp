// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/app.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/patch.h"
#include "common/state_file.h"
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

// Writes a temporary file and renames it over the old one, so a crash or a
// full disk mid-write cannot destroy the existing file.
bool write_file_safely(const std::string& path, const std::vector<u8>& data) {
  const std::string tmp = path + ".tmp";
  std::error_code ec;
  if (!write_file(tmp, data) || (fs::rename(tmp, path, ec), ec)) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

u64 period_ns(double frame_rate) {
  return frame_rate > 0 ? static_cast<u64>(1e9 / frame_rate + 0.5) : FramePacer::kNtscFramePeriodNs;
}

}  // namespace

App::App(Platform& platform, const CoreRegistry& registry, Options options)
    : platform_(platform), registry_(&registry), options_(std::move(options)) {
  muted_ = options_.mute;
}

App::App(Platform& platform, Console& console, Options options)
    : platform_(platform), console_(&console), options_(std::move(options)) {
  muted_ = options_.mute;
  apply_core_options(console);
  open_audio_for(console);
  pacer_ = FramePacer(period_ns(console.frame_rate()));
}

App::~App() {
  thread_.reset();  // stops the worker before the saves are written from here
  flush_save_ram();
}

void App::on_core(const std::function<void(Console&)>& fn) {
  if (!console_) return;
  if (thread_) thread_->call(fn);
  else fn(*console_);
}

void App::with_core_or_notify(const std::function<void()>& fn) {
  if (!has_rom()) return notify("No game loaded");
  on_core([&](Console&) { fn(); });
}

void App::start_thread() {
  thread_ = std::make_unique<EmulationThread>(*console_, [this](Console&, int) { pump_audio(); });
  thread_->set_paused(paused_);
  have_shown_ = false;
  steps_at_flush_ = steps_at_title_ = 0;
  // Unpaced runs (tests, benchmarks) still give the interface a moment per step.
  thread_->start(options_.pace ? period_ns(console_->frame_rate()) : 1'000'000);
}

void App::apply_core_options(Console& c) {
  for (const auto& [id, choice] : options_.core_options) c.set_option(id, choice);
}

void App::open_audio_for(Console& c) {
  const int rate = c.audio_sample_rate();
  if (rate <= 0) {
    audio_open_ = false;
    return;
  }
  if (rate != audio_rate_) {  // (re)open only when the rate changes
    audio_rate_ = rate;
    audio_open_ = platform_.open_audio(rate);
  }
  audio_target_ = static_cast<size_t>(rate * kAudioTargetSeconds);
}

bool App::load_rom(const std::string& path) {
  // Loading replaces the machine's state wholesale: do it with the worker
  // stopped (it is restarted below, or again if the load fails).
  const bool was_threaded = thread_ != nullptr;
  thread_.reset();
  struct Restart {
    App& app;
    bool on;
    ~Restart() {
      if (on && app.console_ && app.has_rom() && !app.thread_) app.start_thread();
    }
  } restart{*this, was_threaded || options_.threaded};
  flush_save_ram();  // the current game's, before it is replaced
  std::vector<u8> data;
  if (!read_file(path, data)) {
    platform_.show_error("Cannot open '" + path + "'.");
    return false;
  }
  const std::string file_name = fs::path(path).filename().string();

  // Soft patch beside the game: <stem>.bps or <stem>.ips.
  std::string patched_with;
  for (const char* ext : {".bps", ".ips"}) {
    const fs::path patch_path = fs::path(path).replace_extension(ext);
    std::vector<u8> patch;
    if (!read_file(patch_path.string(), patch)) continue;
    std::string error;
    if (!apply_patch(data, patch, error)) {
      platform_.show_error("Cannot apply '" + patch_path.filename().string() + "': " + error);
      return false;
    }
    patched_with = patch_path.filename().string();
    break;
  }

  // Pick the console: the fixed one, or the registry's choice (a new core
  // only when the system changes; on failure the old game keeps running).
  Console* target = console_;
  std::unique_ptr<Console> fresh;
  std::string error;
  if (registry_) {
    const CoreEntry* entry = registry_->detect(data.data(), data.size(), file_name, error);
    if (!entry) {
      platform_.show_error("Cannot load '" + file_name + "': " + error);
      return false;
    }
    if (!console_ || console_->system().id != entry->info.id) {
      fresh = entry->create();
      target = fresh.get();
    }
  }
  apply_core_options(*target);
  if (!target->load(data.data(), data.size(), error)) {
    platform_.show_error("Cannot load '" + file_name + "': " + error);
    return false;
  }
  if (fresh) {
    owned_ = std::move(fresh);
    console_ = owned_.get();
  }

  rom_path_ = path;
  paused_ = false;
  input_.clear_all();
  devices_.clear();
  for (const PortDesc& p : console_->ports()) {
    const int d = console_->plugged(static_cast<int>(devices_.size()));
    devices_.push_back(d >= 0 && d < static_cast<int>(p.devices.size()) ? p.devices[static_cast<size_t>(d)]
                                                                         : DeviceDesc{});
  }
  pacer_ = FramePacer(period_ns(console_->frame_rate()));
  frames_since_ram_check_ = 0;
  open_audio_for(*console_);
  while (console_->drain_audio(audio_buf_.data(), 4096) > 0) {
  }
  platform_.clear_audio();
  notify("Loaded " + file_name + (patched_with.empty() ? "" : " (patched with " + patched_with + ")"));
  read_saves();
  return true;
}

void App::read_saves() {
  saves_.clear();
  for (const MemoryRegion& r : persistent_regions(*console_)) {
    SaveFile f{r.id, r.file_ext, {}};
    std::vector<u8> file;
    const std::string path = save_path(r.file_ext);
    if (read_file(path, file)) {
      if (file.size() > r.size) {
        notify("Ignored " + fs::path(path).filename().string() + ": wrong size");
      } else {
        std::copy(file.begin(), file.end(), r.data);  // a shorter file fills the start
      }
    }
    f.on_disk.assign(r.data, r.data + r.size);
    saves_.push_back(std::move(f));
  }
}

std::string App::save_path(const std::string& ext) const {
  return data_path(fs::path(rom_path_).stem().string() + "." + ext);
}

void App::flush_save_ram() {
  if (!has_rom() || !console_) return;
  for (const MemoryRegion& r : persistent_regions(*console_)) {
    auto it = std::find_if(saves_.begin(), saves_.end(), [&](const SaveFile& f) { return f.region_id == r.id; });
    if (it == saves_.end()) continue;
    if (it->on_disk.size() == r.size && std::equal(it->on_disk.begin(), it->on_disk.end(), r.data)) continue;
    std::vector<u8> now(r.data, r.data + r.size);
    const std::string path = save_path(r.file_ext);
    if (!write_file_safely(path, now)) notify("Could not write " + fs::path(path).filename().string());
    it->on_disk = std::move(now);  // also after a failure: retry at the next change, do not nag every second
  }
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
  std::vector<u8> payload;
  console_->save_state(payload);
  const std::string slot = std::to_string(slot_);
  if (payload.empty()) return notify("Could not save state to slot " + slot);
  const auto file = write_state_file(console_->system().id, static_cast<u64>(std::time(nullptr)), console_->video(), payload);
  if (!write_file_safely(state_path(slot_), file)) return notify("Could not save state to slot " + slot);
  notify("State saved (slot " + slot + ")");
}

void App::load_state() {
  if (!has_rom()) return notify("No game loaded");
  const std::string slot = std::to_string(slot_);
  std::vector<u8> file;
  if (!read_file(state_path(slot_), file)) return notify("Slot " + slot + " is empty");
  StateHeader header;
  std::vector<u8> payload;
  std::string error;
  if (!read_state_file(file, header, payload, error)) return notify("Could not load slot " + slot + ": " + error);
  if (header.system_id != console_->system().id)
    return notify("Slot " + slot + " is a " + header.system_id + " state, not " + console_->system().id);
  if (!console_->load_state(payload)) return notify("Could not load slot " + slot + " (wrong game?)");
  notify("State loaded (slot " + slot + ")");
}

void App::screenshot() {
  if (!has_rom()) return notify("No game loaded");
  const VideoFrame v = console_->video();
  if (!v.pixels) return notify("Could not save screenshot");
  std::vector<u32> packed;  // write_bmp wants rows back to back
  for (int y = 0; y < v.height; ++y) {
    const u32* row = v.pixels + static_cast<size_t>(y) * static_cast<size_t>(v.pitch > 0 ? v.pitch : v.width);
    packed.insert(packed.end(), row, row + v.width);
  }
  const std::string stem = fs::path(rom_path_).stem().string();
  for (int n = 1; n < 10000; ++n) {
    char name[32];
    std::snprintf(name, sizeof name, "_%03d.bmp", n);
    const std::string path = data_path(stem + name);
    if (fs::exists(path)) continue;
    notify(write_bmp(path, packed.data(), v.width, v.height) ? "Saved " + fs::path(path).filename().string()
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
      notify(muted_ ? "Sound off" : (audio_open_ || !console_) ? "Sound on" : "Sound on (no audio device)");
      break;
    case Key::R:
      if (!has_rom()) return notify("No game loaded");
      on_core([](Console& c) { c.reset(); });
      notify("Reset");
      break;
    case Key::F5: with_core_or_notify([this] { save_state(); }); break;
    case Key::F8: with_core_or_notify([this] { load_state(); }); break;
    case Key::F11: platform_.toggle_fullscreen(); break;
    case Key::F12: with_core_or_notify([this] { screenshot(); }); break;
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
    case Event::Type::PadAxis:
      input_.axis(e.pad, e.axis, e.value);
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

// `frames`: emulated frames shown since the last call.
void App::update_title(u64 now, u64 frames) {
  // Frames are counted from the first one *after* the window opened, so that k
  // frames span k intervals (counting the opening frame too reads high).
  if (fps_window_start_ == 0) {
    fps_window_start_ = now;
    fps_frames_ = 0;
  } else {
    fps_frames_ += static_cast<int>(frames);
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
  for (size_t n; (n = console_->drain_audio(audio_buf_.data(), 4096)) > 0;)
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
  console_->set_audio_rate_scale(rate_scale_);
}

bool App::step() {
  Event e;
  while (platform_.poll_event(e)) handle(e);
  if (quit_) {
    thread_.reset();
    flush_save_ram();
    return false;
  }

  if (thread_) {
    for (size_t port = 0; port < devices_.size(); ++port)
      thread_->set_input(static_cast<int>(port), input_.state(static_cast<int>(port), devices_[port]));
    thread_->set_paused(paused_);
    thread_->set_frames_per_step(fast_forward_ ? kFastForwardFactor : 1);
    if (thread_->take_frame(shown_)) have_shown_ = true;
    const u64 steps = thread_->steps();
    if (steps - steps_at_flush_ >= static_cast<u64>(kSaveRamCheckFrames)) {
      steps_at_flush_ = steps;
      on_core([this](Console&) { flush_save_ram(); });
    }
    if (have_shown_) platform_.present(shown_.view());
    else platform_.present({blank_.data(), 256, 240, 256, 256, 240});
    // The title's fps counts steps the worker ran, not trips round this loop.
    update_title(platform_.now_ns(), steps - steps_at_title_);
    steps_at_title_ = steps;
    if (options_.pace) platform_.sleep_ns(1'000'000);  // the worker keeps time; just do not spin
    return true;
  }

  if (has_rom() && !paused_) {
    for (size_t port = 0; port < devices_.size(); ++port)
      console_->set_input(static_cast<int>(port), input_.state(static_cast<int>(port), devices_[port]));
    const int frames = fast_forward_ ? kFastForwardFactor : 1;
    for (int i = 0; i < frames; ++i) console_->run_frame();
    pump_audio();
    frames_since_ram_check_ += frames;
    if (frames_since_ram_check_ >= kSaveRamCheckFrames) {
      frames_since_ram_check_ = 0;
      flush_save_ram();
    }
  }

  const VideoFrame v = console_ && has_rom() ? console_->video() : VideoFrame{};
  if (v.pixels) platform_.present(v);
  else platform_.present({blank_.data(), 256, 240, 256, 256, 240});

  const u64 now = platform_.now_ns();
  update_title(now, 1);
  if (options_.pace) platform_.sleep_ns(pacer_.next_wait(now));
  return true;
}

}  // namespace emu::frontend
