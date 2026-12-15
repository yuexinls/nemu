// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/backend.h"

#include <QDateTime>
#include <QMetaObject>
#include <QFileInfo>
#include <QScreen>
#include <algorithm>
#include <chrono>
#include <cmath>

#include "frontend/qt/library.h"
#include "frontend/qt/qt_keys.h"
#include <QDir>
#include <QImage>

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
  s.organized = o.organized;
  s.import_beside_game = o.import_beside_game;
  return s;
}

}  // namespace

Backend::Backend(AudioOutput& audio, const CoreRegistry& registry, Options options, SdlGamepads* pads, QObject* parent)
    : QObject(parent), session_(audio, registry, session_options(options)), pads_(pads),
      snapshot_after_ms_(options.snapshot_after_ms), snapshot_on_close_ms_(options.snapshot_on_close_ms) {
  // The session may report from the emulation thread (a state saved between
  // frames): always hop to the GUI thread.
  session_.on_message = [this](const std::string& m) { post(&Backend::message, m); };
  session_.on_error = [this](const std::string& m) { post(&Backend::error, m); };
  // A new frame (emulation thread): fetch it now, not at the next poll.
  session_.on_frame = [this] { QMetaObject::invokeMethod(this, &Backend::pullFrame, Qt::QueuedConnection); };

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

Backend::~Backend() {
  endPlay();
  timer_.stop();
  if (window_) disconnect(window_, nullptr, this, nullptr);
}

void Backend::attachWindow(QQuickWindow* window) {
  if (window == window_) return;
  if (window_) disconnect(window_, nullptr, this, nullptr);
  window_ = window;
  if (!window) return;
  sync_allowed_ = QQuickWindow::graphicsApi() != QSGRendererInterface::Software;
  auto read_refresh = [this] {
    refresh_hz_ = window_ && window_->screen() ? window_->screen()->refreshRate() : 0.0;
  };
  read_refresh();
  connect(window, &QWindow::screenChanged, this, read_refresh);
  // DirectConnection: runs on the render thread, right after each present.
  connect(window, &QQuickWindow::frameSwapped, this, &Backend::onFrameSwapped, Qt::DirectConnection);
}

void Backend::updateRunning() {
  running_ = hasGame() && !session_.paused();
  if (running_ && sync_allowed_) emit renderWanted();  // restart the refresh loop
}

// Render thread. Measures how far apart presents are; once they come one per
// screen refresh (vsync), each refresh ticks the emulation. Any doubt (no
// vsync, paused, minimized) and the emulation thread keeps its own time.
void Backend::onFrameSwapped() {
  if (test_swaps_) return;
  swapped(static_cast<u64>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count()));
}

void Backend::swapped(u64 now) {
  const double hz = refresh_hz_;
  const bool want = sync_allowed_ && running_ && !sync_failed_ && hz >= 20 && hz <= 1000;
  if (!want) {
    if (sync_on_) {
      sync_on_ = false;
      session_.set_display_sync(false);
    }
    last_swap_ns_ = 0;
    swap_samples_ = 0;
    return;
  }
  if (last_swap_ns_ != 0) {
    const double dt = static_cast<double>(now - last_swap_ns_) * 1e-9;
    if (dt < 0.25) {  // a stall (window dragged...) is not a refresh interval
      swap_interval_ = swap_samples_ == 0 ? dt : swap_interval_ * 0.9 + dt * 0.1;
      ++swap_samples_;
    }
  }
  last_swap_ns_ = now;
  const double ratio = swap_interval_ * hz;  // 1 when presents follow the refresh
  if (!sync_on_ && swap_samples_ >= 30 && std::abs(ratio - 1) < 0.1) {
    sync_on_ = true;
    carry_ = 0;
    session_.set_display_sync(true);
  } else if (swap_samples_ >= 30 && ratio < 0.8) {  // presents are not throttled: no vsync
    sync_failed_ = true;
    if (sync_on_) {
      sync_on_ = false;
      session_.set_display_sync(false);
    }
    return;
  }
  if (sync_on_) session_.tick(frames_for_vsync(hz, core_hz_, carry_));
  // Keep refreshing every vsync while the game runs, frame or not.
  QMetaObject::invokeMethod(this, &Backend::renderWanted, Qt::QueuedConnection);
}

void Backend::pullFrame() {
  if (session_.take_frame(frame_)) emit frameReady();
}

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
  // The library knows the game by content: hash before loading (the file is
  // read either way). A failed load leaves the previous game running.
  const QString hash = library_ ? library_->recordFile(path) : QString();
  if (hasGame()) {
    const QString prev_hash = game_hash_;
    endPlay();  // before its frame and console are replaced
    if (!session_.load(path.toStdString())) {
      game_hash_ = prev_hash;
      if (library_) session_id_ = library_->beginSession(game_hash_);
      return false;
    }
  } else if (!session_.load(path.toStdString())) {
    return false;
  }
  game_hash_ = hash;
  session_id_ = library_ ? library_->beginSession(hash) : 0;
  played_ms_ = written_ms_ = 0;
  last_poll_ms_ = 0;
  snapshot_taken_ = false;
  input_.clear_all();
  frame_ = FrameCopy{};
  fps_serial_ = 0;
  core_hz_ = session_.frame_rate();
  emit gameChanged();
  if (was_paused) emit pausedChanged();  // loading unpauses
  updateRunning();
  return true;
}

void Backend::setLibrary(Library* library) { library_ = library; }

void Backend::closeGame() {
  if (!hasGame()) return;
  endPlay();
  session_.close();
  game_hash_.clear();
  frame_ = FrameCopy{};
  input_.clear_all();
  setFastForward(false);
  emit gameChanged();
  emit pausedChanged();
  updateRunning();
}

void Backend::endPlay() {
  if (!hasGame()) return;
  if (library_ && session_id_ > 0) library_->updateSession(session_id_, played_ms_ / 1000);
  if (played_ms_ >= snapshot_on_close_ms_) takeSnapshot();
  session_id_ = 0;
}

// The newest frame, at the console's display size, as the game's picture in the library.
void Backend::takeSnapshot() {
  if (!library_ || game_hash_.isEmpty() || frame_.pixels.empty()) return;
  QImage img(frame_.width, frame_.height, QImage::Format_RGB32);
  for (int y = 0; y < frame_.height; ++y) {
    const u32* src = frame_.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(frame_.width);
    auto* dst = reinterpret_cast<u32*>(img.scanLine(y));
    for (int x = 0; x < frame_.width; ++x) dst[x] = src[x] | 0xff000000u;
  }
  if (frame_.display_width > 0 && frame_.display_height > 0 &&
      (frame_.display_width != frame_.width || frame_.display_height != frame_.height))
    img = img.scaled(frame_.display_width, frame_.display_height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  const QString path = library_->snapshotPath(game_hash_);
  QDir().mkpath(QFileInfo(path).absolutePath());
  if (img.save(path, "PNG")) {
    library_->noteSnapshot(game_hash_);
    snapshot_taken_ = true;
  }
}

void Backend::setPaused(bool paused) {
  if (paused == session_.paused() || !hasGame()) return;
  session_.set_paused(paused);
  updateRunning();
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

  // Play time: real time while the game runs (not paused); a stall of the
  // program (a dragged window, a sleeping laptop) counts as at most a second.
  const qint64 t = QDateTime::currentMSecsSinceEpoch();
  if (last_poll_ms_ > 0 && !session_.paused()) played_ms_ += std::min<qint64>(t - last_poll_ms_, 1000);
  last_poll_ms_ = t;
  if (library_ && session_id_ > 0 && played_ms_ - written_ms_ >= kSessionWriteMs) {
    written_ms_ = played_ms_;
    library_->updateSession(session_id_, played_ms_ / 1000);
  }
  if (!snapshot_taken_ && played_ms_ >= snapshot_after_ms_) takeSnapshot();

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
