// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/backend.h"

#include <QDateTime>
#include <QMetaObject>

#include "frontend/sdl/sdl_gamepads.h"

namespace emu::frontend {

namespace {

Session::Options session_options(const Backend::Options& o) {
  Session::Options s;
  s.data_dir = o.data_dir;
  s.mute = o.mute;
  s.core_options = o.core_options;
  s.threaded = true;  // the GUI thread must never wait for a frame
  s.pace = o.pace;
  return s;
}

}  // namespace

Backend::Backend(AudioOutput& audio, const CoreRegistry& registry, Options options, SdlGamepads* pads, QObject* parent)
    : QObject(parent), session_(audio, registry, session_options(options)), pads_(pads) {
  // The session may report from the emulation thread (a state saved between
  // frames): always hop to the GUI thread.
  session_.on_message = [this](const std::string& m) { post(&Backend::message, m); };
  session_.on_error = [this](const std::string& m) { post(&Backend::error, m); };

  QStringList all;
  for (const CoreEntry& c : registry.cores()) {
    QStringList patterns;
    for (const std::string& ext : c.info.extensions) patterns << "*." + QString::fromStdString(ext);
    if (patterns.isEmpty()) continue;
    name_filters_ << QString::fromStdString(c.info.name) + " (" + patterns.join(' ') + ")";
    all << patterns;
  }
  all.removeDuplicates();
  if (!all.isEmpty()) name_filters_.prepend("Games (" + all.join(' ') + ")");
  name_filters_ << "All files (*)";

  timer_.setTimerType(Qt::PreciseTimer);
  connect(&timer_, &QTimer::timeout, this, &Backend::poll);
  timer_.start(kPollMs);
}

Backend::~Backend() { timer_.stop(); }

void Backend::post(void (Backend::*signal)(const QString&), const std::string& text) {
  const QString t = QString::fromStdString(text);
  QMetaObject::invokeMethod(this, [this, signal, t] { emit (this->*signal)(t); }, Qt::QueuedConnection);
}

QString Backend::systemName() const {
  Console* c = const_cast<Session&>(session_).console();
  return c && hasGame() ? QString::fromStdString(c->system().name) : QString();
}

bool Backend::openUrl(const QUrl& url) {
  return openFile(url.isLocalFile() ? url.toLocalFile() : url.toString());
}

bool Backend::openFile(const QString& path) {
  const bool was_paused = session_.paused();
  if (!session_.load(path.toStdString())) return false;
  input_.clear_all();
  frame_ = FrameCopy{};
  fps_serial_ = 0;
  emit gameChanged();
  if (was_paused) emit pausedChanged();  // loading unpauses
  return true;
}

void Backend::setPaused(bool paused) {
  if (paused == session_.paused() || !hasGame()) return;
  session_.set_paused(paused);
  emit pausedChanged();
  emit message(paused ? "Paused" : "Resumed");
}

void Backend::setMuted(bool muted) {
  if (muted == session_.muted()) return;
  session_.set_muted(muted);
  emit mutedChanged();
  emit message(muted ? "Sound off" : (session_.audio_available() || !hasGame()) ? "Sound on" : "Sound on (no audio device)");
}

void Backend::setSlot(int slot) {
  if (slot < 1 || slot > kSlots || slot == slot_) return;
  slot_ = slot;
  emit slotChanged();
  emit message("Slot " + QString::number(slot));
}

void Backend::setFastForward(bool on) {
  if (on == session_.fast_forward()) return;
  session_.set_fast_forward(on);
  emit fastForwardChanged();
}

void Backend::setWindowActive(bool active) {
  window_active_ = active;
  if (!active) {  // key-up events are lost with the focus: never leave buttons stuck
    input_.clear_all();
    setFastForward(false);
  }
}

void Backend::key(Key k, bool down) {
  if (k == Key::Tab) setFastForward(down);
  input_.key(k, down);
}

void Backend::poll() {
  if (pads_) {
    pads_->poll(pad_events_);
    for (; !pad_events_.empty(); pad_events_.pop_front()) {
      const Event& e = pad_events_.front();
      switch (e.type) {
        case Event::Type::PadDown:
        case Event::Type::PadUp:
          if (window_active_) input_.pad(e.pad, e.button, e.type == Event::Type::PadDown);
          break;
        case Event::Type::PadAxis:
          if (window_active_) input_.axis(e.pad, e.axis, e.value);
          break;
        case Event::Type::PadAdded:
          emit message("Gamepad " + QString::number(e.pad + 1) + " connected");
          break;
        case Event::Type::PadRemoved:
          input_.clear_pad(e.pad);
          emit message("Gamepad " + QString::number(e.pad + 1) + " disconnected");
          break;
        default:
          break;
      }
    }
    if (!window_active_) input_.clear_all();
  }
  if (!hasGame()) return;
  session_.set_input(input_);
  session_.upkeep();
  if (session_.take_frame(frame_)) emit frameReady();

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (fps_since_ms_ == 0 || fps_serial_ == 0) {
    fps_since_ms_ = now;
    fps_serial_ = session_.steps();
  } else if (now - fps_since_ms_ >= 500) {
    const u64 steps = session_.steps();
    const double fps = static_cast<double>(steps - fps_serial_) * 1000.0 / static_cast<double>(now - fps_since_ms_);
    fps_serial_ = steps;
    fps_since_ms_ = now;
    if (fps != fps_) {
      fps_ = fps;
      emit fpsChanged();
    }
  }
}

}  // namespace emu::frontend
