// Copyright (c) 2026 Nukora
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

#include "frontend/qt/achievements.h"
#include "frontend/qt/library.h"
#include "frontend/qt/qt_keys.h"
#include <QDir>
#include <QImage>
#include <QThreadPool>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QShortcutEvent>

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
  session_.on_log = [](const std::string& m) { qInfo("%s", m.c_str()); };
  // The interface thread's own stalls (it draws the picture): a timer that
  // fires late says how long the thread was busy elsewhere.
  stall_clock_.start();
  stall_timer_.setInterval(50);
  connect(&stall_timer_, &QTimer::timeout, this, [this] {
    const qint64 gap = stall_clock_.restart();
    if (gap >= 300 && session_.has_game()) qInfo("interface thread blocked for about %lld ms", static_cast<long long>(gap - 50));
  });
  stall_timer_.start();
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
  endCapture();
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
  double refreshes = 1;  // screen refreshes since the last present (1 if unknown)
  if (last_swap_ns_ != 0) {
    const double dt = static_cast<double>(now - last_swap_ns_) * 1e-9;
    if (dt < 0.25) {  // a stall (window dragged...) is not a refresh interval
      swap_interval_ = swap_samples_ == 0 ? dt : swap_interval_ * 0.9 + dt * 0.1;
      ++swap_samples_;
      refreshes = dt * hz;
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
  } else if (sync_on_ && swap_samples_ >= 30 && ratio > 1.5) {
    // Presents keep missing refreshes (a busy machine, a variable-refresh
    // screen): the emulation keeps its own time until they follow the screen again.
    sync_on_ = false;
    session_.set_display_sync(false);
  }
  // (Frames by the refreshes that really passed: a missed one is caught up, not lost.)
  if (sync_on_) session_.tick(frames_for_vsync(hz, core_hz_, carry_, refreshes));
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

QString Backend::systemId() const {
  Console* c = const_cast<Session&>(session_).console();
  return c && hasGame() ? QString::fromStdString(c->system().id) : QString();
}

bool Backend::openUrl(const QUrl& url) {
  return openFile(url.isLocalFile() ? url.toLocalFile() : url.toString());
}

bool Backend::openFile(const QString& path) {
  const bool was_paused = session_.paused();
  // The library knows the game by content: hash before loading (the file is
  // read either way). A failed load leaves the previous game running.
  const QString hash = library_ ? library_->recordFile(path) : QString();
  // Mods of the game to load (its own list; nothing for a game the library does not know).
  std::vector<std::string> mods;
  if (library_)
    for (const QString& m : library_->enabledModFiles(hash)) mods.push_back(m.toStdString());
  session_.set_load_patches(mods);
  if (achievements_) achievements_->beforeLoad();
  if (hasGame()) {
    const QString prev_hash = game_hash_;
    endPlay();  // before its frame and console are replaced
    if (!session_.load(path.toStdString())) {
      game_hash_ = prev_hash;
      if (library_) session_id_ = library_->beginSession(game_hash_);
      if (achievements_) achievements_->loadFailed();
      return false;
    }
  } else if (!session_.load(path.toStdString())) {
    return false;
  }
  if (achievements_) {
    // RetroAchievements knows games as they are dumped: none while mods change them.
    const QFileInfo info(path);
    const bool beside_patch = QFileInfo::exists(info.dir().filePath(info.completeBaseName() + ".ips")) ||
                              QFileInfo::exists(info.dir().filePath(info.completeBaseName() + ".bps"));
    Console* c = session_.console();
    achievements_->startGame(c ? QString::fromStdString(c->system().id) : QString(), path, !mods.empty() || beside_patch);
  }
  game_hash_ = hash;
  active_cheats_ = 0;
  applyCheats();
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

void Backend::setLibrary(Library* library) {
  if (library_) disconnect(library_, nullptr, this, nullptr);
  library_ = library;
  if (library_)
    connect(library_, &Library::cheatsChanged, this, [this](const QString& hash) {
      if (hash == game_hash_) applyCheats();
    });
}

void Backend::setAchievements(Achievements* achievements) {
  achievements_ = achievements;
  // Keep each game's list in the library (the library shows it with no game running).
  auto keep = [this] {
    if (!achievements_ || !achievements_->gameActive() || !library_ || game_hash_.isEmpty()) return;
    // An active game always has achievements: an empty list means one is being unloaded,
    // and must not replace the list the library keeps.
    const QVariantList list = achievements_->achievementList();
    if (!list.isEmpty()) library_->storeAchievements(game_hash_, list);
  };
  connect(achievements, &Achievements::progressChanged, this, keep);
  connect(achievements, &Achievements::gameChanged, this, keep);
  // (Set once, before any game: the emulation thread calls it after every frame.)
  // A replay is not the player playing: no unlocks from it.
  session_.each_frame = [a = achievements, s = &session_](Console& c) {
    if (s->movie_mode() != Session::MovieMode::Playing) a->doFrame(c);
  };
}

void Backend::reset() {
  session_.reset();
  if (achievements_ && hasGame()) achievements_->reset();
}

void Backend::loadState() {
  session_.load_state(slot_);
  if (achievements_ && hasGame()) achievements_->reset();  // (progress counters start over)
}

QString Backend::checkCheat(const QString& code) const {
  Console* c = const_cast<Session&>(session_).console();
  if (!c || !hasGame()) return QStringLiteral("Start the game first");
  std::vector<Cheat> parsed;
  std::string err;
  return parse_cheat(c->system().id, code.toStdString(), c->memory_regions(), parsed, err) ? QString()
                                                                                         : QString::fromStdString(err);
}

void Backend::applyCheats() {
  Console* c = session_.console();
  if (!c || !hasGame()) return;
  std::vector<Cheat> all;
  int count = 0;
  if (library_)
    for (const QVariant& v : library_->cheats(game_hash_)) {
      const QVariantMap m = v.toMap();
      if (!m.value("enabled").toBool()) continue;
      std::vector<Cheat> parsed;
      std::string err;
      if (!parse_cheat(c->system().id, m.value("code").toString().toStdString(), c->memory_regions(), parsed, err)) {
        emit message("Cheat '" + m.value("code").toString() + "' skipped: " + QString::fromStdString(err));
        continue;
      }
      all.insert(all.end(), parsed.begin(), parsed.end());
      ++count;
    }
  session_.set_cheats(all);
  if (count != active_cheats_ || count > 0) {
    active_cheats_ = count;
    emit cheatsApplied();
  }
}

// ---- input recordings ----------------------------------------------------------

QUrl Backend::recordingsFolder() const {
  return hasGame() ? QUrl::fromLocalFile(QString::fromStdString(session_.recordings_dir())) : QUrl();
}

void Backend::recordMovie() {
  if (!hasGame()) return;
  if (session_.record_movie(session_.next_recording_path()) && achievements_) achievements_->reset();  // (a power-on)
  updateMovie();
}

void Backend::playMovie(const QUrl& file) {
  if (!hasGame()) return;
  if (session_.play_movie(file.isLocalFile() ? file.toLocalFile().toStdString() : file.toString().toStdString()) &&
      achievements_)
    achievements_->reset();
  updateMovie();
}

void Backend::stopMovie() {
  session_.stop_movie();
  updateMovie();
}

void Backend::updateMovie() {
  const int mode = static_cast<int>(session_.movie_mode());
  if (mode != movie_mode_) {
    movie_mode_ = mode;
    emit movieChanged();
  }
  QString time, length;
  if (hasGame()) {
    time = QString::fromStdString(session_.run_time());
    if (mode == static_cast<int>(Session::MovieMode::Playing))
      length = QString::fromStdString(Movie::format_time(session_.movie_length(), session_.frame_rate()));
  }
  if (time != run_time_ || length != movie_length_) {
    run_time_ = time;
    movie_length_ = length;
    emit runTimeChanged();
  }
}

void Backend::restartGame() {
  if (hasGame()) openFile(gamePath());
}

double Backend::pixelAspect() const {
  Console* c = const_cast<Session&>(session_).console();
  return c && hasGame() && c->system().pixel_aspect > 0 ? c->system().pixel_aspect : 1.0;
}

void Backend::setNoSpriteLimit(bool on) {
  if (on == noSpriteLimit()) return;
  session_.set_core_option("sprite_limit", on ? 1 : 0);
  emit noSpriteLimitChanged();
}

void Backend::setVolume(int percent) {
  const int before = session_.volume();
  session_.set_volume(percent);
  if (session_.volume() != before) emit volumeChanged();
}

// ---- remapping ---------------------------------------------------------------

namespace {

// The keys Main.qml's shortcuts use while a game runs: a game button bound to
// one would never see it.
const char* reserved_key(Key k) {
  switch (k) {
    case Key::Tab: return "fast-forward";
    case Key::P: return "pause";
    case Key::R: return "reset";
    case Key::M: return "mute";
    case Key::F5: return "save state";
    case Key::F8: return "load state";
    case Key::F11: return "fullscreen";
    case Key::F12: return "screenshot";
    case Key::Num1:
    case Key::Num2:
    case Key::Num3:
    case Key::Num4: return "state slot";
    default: return nullptr;
  }
}

}  // namespace

QVariantList Backend::bindableRoles() const {
  QVariantList out;
  for (int r = 1; r < static_cast<int>(Role::Count_); ++r)
    if (is_button_role(static_cast<Role>(r)))
      out.push_back(QVariantMap{{"role", r}, {"label", QString::fromLatin1(role_label(static_cast<Role>(r)))}});
  return out;
}

QString Backend::keysText(int role) const {
  QStringList names;
  if (role > 0 && role < static_cast<int>(Role::Count_))
    for (Key k : bindings().keys[static_cast<size_t>(role)]) names << QString::fromUtf8(key_label(k));
  return names.join(", ");
}

QString Backend::buttonsText(int role) const {
  QStringList names;
  if (role > 0 && role < static_cast<int>(Role::Count_))
    for (PadButton b : bindings().buttons[static_cast<size_t>(role)]) names << QString::fromUtf8(pad_button_label(b));
  return names.join(", ");
}

QString Backend::buttonsShortText(int role) const {
  QStringList names;
  if (role > 0 && role < static_cast<int>(Role::Count_))
    for (PadButton b : bindings().buttons[static_cast<size_t>(role)]) names << QString::fromUtf8(pad_button_short(b));
  return names.join(", ");
}

QString Backend::bindingsText() const { return QString::fromStdString(bindings().to_text()); }

void Backend::setBindings(const Bindings& b) {
  input_.set_bindings(b);
  input_.clear_all();  // a key held under the old table must not stay held
  ++bindings_revision_;
  emit bindingsChanged();
}

void Backend::setBindingsText(const QString& text) { setBindings(Bindings::from_text(text.toStdString())); }

void Backend::resetBindings() {
  setBindings(Bindings::defaults());
  emit message("Controls set back to the defaults");
}

void Backend::clearBinding(int role, bool pad) {
  if (!is_button_role(static_cast<Role>(role))) return;
  Bindings b = bindings();
  if (pad) b.buttons[static_cast<size_t>(role)].clear();
  else b.keys[static_cast<size_t>(role)].clear();
  setBindings(b);
}

void Backend::startCapture(int role, bool pad) {
  if (!is_button_role(static_cast<Role>(role))) return;
  if (capture_role_ < 0) qApp->installEventFilter(this);  // keys reach us before any item or shortcut
  capture_role_ = role;
  capture_pad_ = pad;
  emit captureChanged();
}

void Backend::cancelCapture() { endCapture(); }

void Backend::endCapture() {
  if (capture_role_ < 0) return;
  qApp->removeEventFilter(this);
  capture_role_ = -1;
  emit captureChanged();
}

void Backend::bindCaptured(Key k, PadButton button) {
  const auto role = static_cast<size_t>(capture_role_);
  Bindings b = bindings();
  for (size_t r = 0; r < Bindings::kRoles; ++r) {  // one key, one role
    if (k != Key::Unknown) std::erase(b.keys[r], k);
    if (button != PadButton::Unknown) std::erase(b.buttons[r], button);
  }
  if (k != Key::Unknown) b.keys[role].push_back(k);
  if (button != PadButton::Unknown) b.buttons[role].push_back(button);
  endCapture();
  setBindings(b);
}

bool Backend::eventFilter(QObject* watched, QEvent* event) {
  if (capture_role_ < 0) return QObject::eventFilter(watched, event);
  if (event->type() == QEvent::Shortcut) {  // a key of Nukora's own (P, F5...)
    const auto* se = static_cast<QShortcutEvent*>(event);
    emit message(se->key().toString(QKeySequence::NativeText) + " is one of Nukora's own keys: choose another");
    return true;
  }
  if (event->type() == QEvent::ShortcutOverride) return false;  // let the shortcut system decide
  if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease) return false;
  auto* ke = static_cast<QKeyEvent*>(event);
  if (event->type() == QEvent::KeyRelease || ke->isAutoRepeat()) return true;
  if (ke->key() == Qt::Key_Escape) {
    endCapture();
    return true;
  }
  if (capture_pad_) return true;  // waiting for a gamepad button: keys do nothing (but Esc)
  const Key k = key_from_qt(ke->key(), ke->nativeScanCode(), ke->nativeVirtualKey(), ke->modifiers());
  if (k == Key::Unknown) {
    emit message("That key cannot be used: choose another");
    return true;
  }
  if (const char* what = reserved_key(k)) {
    emit message(QString::fromUtf8(key_label(k)) + " is Nukora's " + what + " key: choose another");
    return true;
  }
  bindCaptured(k, PadButton::Unknown);
  return true;
}

void Backend::padEvent(const Event& e) {
  switch (e.type) {
    case Event::Type::PadDown:
      if (capture_role_ >= 0 && capture_pad_) {  // remapping: this button
        if (e.button != PadButton::Unknown) bindCaptured(Key::Unknown, e.button);
        break;
      }
      [[fallthrough]];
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

void Backend::closeGame() {
  if (!hasGame()) return;
  endPlay();
  if (achievements_) achievements_->stopGame();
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
  snapshot_taken_ = true;  // (one attempt a session)
  // Encoded and written on a pool thread: the interface thread draws the game.
  QPointer<Library> library = library_;
  const QString hash = game_hash_;
  QThreadPool::globalInstance()->start([img = std::move(img), path, library, hash] {
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!img.save(path, "PNG")) return;
    QMetaObject::invokeMethod(qApp, [library, hash] {  // (back on the interface thread)
      if (library) library->noteSnapshot(hash);
    }, Qt::QueuedConnection);
  });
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
  updateMovie();
  if (pads_) {
    pads_->poll(pad_events_);
    for (; !pad_events_.empty(); pad_events_.pop_front()) padEvent(pad_events_.front());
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
  if (achievements_ && session_.paused() && t - last_idle_ms_ >= 1000) {  // (running: the frames do this)
    last_idle_ms_ = t;
    achievements_->idle();
  }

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
