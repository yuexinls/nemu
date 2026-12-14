// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// A scripted Platform for tests: events are queued by the test, time only moves
// when the App sleeps, and everything the App shows is recorded.
#include <deque>
#include <string>
#include <vector>

#include "frontend/platform.h"

namespace test {

class FakePlatform : public emu::frontend::Platform {
 public:
  using Event = emu::frontend::Event;
  using Key = emu::frontend::Key;
  using PadButton = emu::frontend::PadButton;

  std::deque<Event> events;
  emu::u64 clock = 1'000'000'000;
  emu::u64 total_slept = 0;
  int presents = 0;
  int fullscreen_toggles = 0;
  std::vector<emu::u32> last_frame;
  int last_w = 0, last_h = 0;
  std::string title;
  std::vector<std::string> titles;  // every distinct title set, in order
  std::vector<std::string> errors;

  bool poll_event(Event& out) override {
    if (events.empty()) return false;
    out = events.front();
    events.pop_front();
    return true;
  }
  void present(const emu::u32* pixels, int w, int h) override {
    last_frame.assign(pixels, pixels + w * h);
    last_w = w;
    last_h = h;
    ++presents;
  }
  emu::u64 now_ns() override { return clock; }
  void sleep_ns(emu::u64 ns) override {
    clock += ns;
    total_slept += ns;
  }
  void set_title(const std::string& t) override {
    title = t;
    titles.push_back(t);
  }
  void toggle_fullscreen() override { ++fullscreen_toggles; }
  void show_error(const std::string& m) override { errors.push_back(m); }

  // Sound: a queue the test drains by hand (play()).
  bool has_audio = true;
  int audio_rate = 0;
  std::vector<emu::s16> audio;  // everything queued so far, interleaved stereo
  emu::u64 queued_frames = 0;    // not yet "played"
  int audio_clears = 0;
  bool open_audio(int rate) override {
    audio_rate = rate;
    return has_audio;
  }
  void queue_audio(const emu::s16* frames, size_t count) override {
    audio.insert(audio.end(), frames, frames + 2 * count);
    queued_frames += count;
  }
  size_t audio_queued() override { return static_cast<size_t>(queued_frames); }
  void clear_audio() override {
    queued_frames = 0;
    ++audio_clears;
  }
  void play(emu::u64 frames) { queued_frames = frames > queued_frames ? 0 : queued_frames - frames; }

  // --- scripting helpers ---
  void key_down(Key k) { push(Event::Type::KeyDown, k); }
  void key_up(Key k) { push(Event::Type::KeyUp, k); }
  void tap(Key k) {
    key_down(k);
    key_up(k);
  }
  void pad_down(int slot, PadButton b) { pad_event(Event::Type::PadDown, slot, b); }
  void pad_up(int slot, PadButton b) { pad_event(Event::Type::PadUp, slot, b); }
  void drop(const std::string& path) {
    Event e;
    e.type = Event::Type::DropFile;
    e.path = path;
    events.push_back(e);
  }
  void simple(Event::Type t) {
    Event e;
    e.type = t;
    events.push_back(e);
  }

 private:
  void push(Event::Type t, Key k) {
    Event e;
    e.type = t;
    e.key = k;
    events.push_back(e);
  }
  void pad_event(Event::Type t, int slot, PadButton b) {
    Event e;
    e.type = t;
    e.pad = slot;
    e.button = b;
    events.push_back(e);
  }
};

}  // namespace test
