// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/app.h"

#include <cstdio>

namespace emu::frontend {

namespace {
constexpr u64 kMessageNs = 2'000'000'000;
constexpr u64 kFpsWindowNs = 500'000'000;

u64 period_ns(double frame_rate) { return static_cast<u64>(1e9 / frame_rate + 0.5); }
}  // namespace

Session::Options App::session_options(const Options& o) {
  Session::Options s;
  s.data_dir = o.data_dir;
  s.mute = o.mute;
  s.core_options = o.core_options;
  s.threaded = o.threaded;
  s.pace = o.pace;
  s.organized = o.organized;
  s.import_beside_game = o.import_beside_game;
  return s;
}

App::App(Platform& platform, const CoreRegistry& registry, Options options)
    : platform_(platform), options_(std::move(options)), session_(platform, registry, session_options(options_)) {
  wire();
}

App::App(Platform& platform, Console& console, Options options)
    : platform_(platform), options_(std::move(options)), session_(platform, console, session_options(options_)) {
  wire();
  pacer_ = FramePacer(period_ns(session_.frame_rate()));
}

void App::wire() {
  session_.on_message = [this](const std::string& m) { notify(m); };
  session_.on_error = [this](const std::string& m) { platform_.show_error(m); };
}

bool App::load_rom(const std::string& path) {
  if (!session_.load(path)) return false;
  input_.clear_all();
  pacer_ = FramePacer(period_ns(session_.frame_rate()));
  have_shown_ = false;
  steps_at_title_ = 0;
  return true;
}

void App::notify(const std::string& message) {
  message_ = message;
  message_until_ns_ = platform_.now_ns() + kMessageNs;
}

void App::hotkey(Key k) {
  switch (k) {
    case Key::Escape: quit_ = true; break;
    case Key::P:
      session_.set_paused(!session_.paused());
      notify(session_.paused() ? "Paused" : "Resumed");
      break;
    case Key::M:
      session_.set_muted(!session_.muted());
      notify(session_.muted() ? "Sound off"
                              : (session_.audio_available() || !session_.console()) ? "Sound on"
                                                                                    : "Sound on (no audio device)");
      break;
    case Key::R: session_.reset(); break;
    case Key::F5: session_.save_state(slot_); break;
    case Key::F8: session_.load_state(slot_); break;
    case Key::F11: platform_.toggle_fullscreen(); break;
    case Key::F12: session_.screenshot(); break;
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
      if (e.key == Key::Tab) session_.set_fast_forward(true);
      hotkey(e.key);
      input_.key(e.key, true);
      break;
    case Event::Type::KeyUp:
      if (e.key == Key::Tab) session_.set_fast_forward(false);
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
      session_.set_fast_forward(false);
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
  std::string title = "Nukora";
  if (has_rom()) title += " - " + session_.game_name();
  else title += " - drop a ROM on the window";
  if (now < message_until_ns_) {
    title += " - " + message_;
  } else {
    if (session_.paused()) title += " [paused]";
    if (session_.fast_forward()) title += " [fast-forward]";
    if (session_.movie_mode() == Session::MovieMode::Recording) title += " [REC " + session_.run_time() + "]";
    if (session_.movie_mode() == Session::MovieMode::Playing)
      title += " [replay " + session_.run_time() + " / " +
               Movie::format_time(session_.movie_length(), session_.frame_rate()) + "]";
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

bool App::step() {
  Event e;
  while (platform_.poll_event(e)) handle(e);
  if (quit_) {
    session_.flush_saves();
    return false;
  }
  session_.set_input(input_);

  if (session_.threaded()) {
    if (session_.take_frame(shown_)) have_shown_ = true;
    session_.upkeep();
    if (have_shown_) platform_.present(shown_.view());
    else platform_.present({blank_.data(), 256, 240, 256, 256, 240});
    // The title's fps counts steps the worker ran, not trips round this loop.
    const u64 steps = session_.steps();
    update_title(platform_.now_ns(), steps - steps_at_title_);
    steps_at_title_ = steps;
    if (options_.pace) platform_.sleep_ns(1'000'000);  // the worker keeps time; just do not spin
    return true;
  }

  session_.run_step();
  const VideoFrame v = session_.frame();
  if (v.pixels) platform_.present(v);
  else platform_.present({blank_.data(), 256, 240, 256, 256, 240});
  const u64 now = platform_.now_ns();
  update_title(now, 1);
  if (options_.pace) platform_.sleep_ns(pacer_.next_wait(now));
  return true;
}

}  // namespace emu::frontend
