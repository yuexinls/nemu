// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/core_registry.h"
#include "frontend/audio_output.h"
#include "frontend/emu_thread.h"
#include "frontend/input_map.h"
#include "frontend/platform.h"
#include "frontend/session.h"

namespace emu::frontend {

class SdlGamepads;

// The Qt shell's link to the emulator: a threaded Session, the input mapper,
// and SDL's gamepads, polled on a timer. QML sees properties and commands;
// the EmulatorView takes the newest frame from here. Lives on the GUI thread.
class Backend : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(bool hasGame READ hasGame NOTIFY gameChanged)
  Q_PROPERTY(QString gameName READ gameName NOTIFY gameChanged)
  Q_PROPERTY(QString systemName READ systemName NOTIFY gameChanged)
  Q_PROPERTY(QStringList nameFilters READ nameFilters CONSTANT)
  Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
  Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
  Q_PROPERTY(bool fastForward READ fastForward NOTIFY fastForwardChanged)
  Q_PROPERTY(int slot READ slot WRITE setSlot NOTIFY slotChanged)
  Q_PROPERTY(double fps READ fps NOTIFY fpsChanged)
  Q_PROPERTY(bool audioAvailable READ audioAvailable NOTIFY gameChanged)

 public:
  struct Options {
    std::string data_dir;  // empty = beside the game
    bool mute = false;
    bool pace = true;      // tests turn this off
    std::vector<std::pair<std::string, int>> core_options;
  };
  static constexpr int kSlots = 4;
  static constexpr int kPollMs = 2;  // input, frames and upkeep

  // `pads` may be null (no gamepads).
  Backend(AudioOutput& audio, const CoreRegistry& registry, Options options, SdlGamepads* pads = nullptr,
          QObject* parent = nullptr);
  ~Backend() override;

  bool hasGame() const { return session_.has_game(); }
  QString gameName() const { return QString::fromStdString(session_.game_name()); }
  QString systemName() const;
  QStringList nameFilters() const { return name_filters_; }
  bool paused() const { return session_.paused(); }
  void setPaused(bool paused);
  bool muted() const { return session_.muted(); }
  void setMuted(bool muted);
  bool fastForward() const { return session_.fast_forward(); }
  int slot() const { return slot_; }
  void setSlot(int slot);
  double fps() const { return fps_; }
  bool audioAvailable() const { return session_.audio_available(); }

  Q_INVOKABLE bool openUrl(const QUrl& url);
  Q_INVOKABLE bool openFile(const QString& path);
  Q_INVOKABLE void reset() { session_.reset(); }
  Q_INVOKABLE void saveState() { session_.save_state(slot_); }
  Q_INVOKABLE void loadState() { session_.load_state(slot_); }
  Q_INVOKABLE void screenshot() { session_.screenshot(); }
  // The window lost the focus (or got it back): no key stays held, and pads
  // are ignored while another program is in front.
  Q_INVOKABLE void setWindowActive(bool active);

  // From the EmulatorView, which has the keyboard focus.
  void key(Key k, bool down);

  // The newest frame (empty before the first one); GUI thread, or the render
  // thread while the GUI thread is blocked in a scene-graph sync.
  const FrameCopy& frame() const { return frame_; }
  Session& session() { return session_; }
  const InputMapper& input() const { return input_; }

 signals:
  void gameChanged();
  void pausedChanged();
  void mutedChanged();
  void fastForwardChanged();
  void slotChanged();
  void fpsChanged();
  void frameReady();
  void message(const QString& text);  // status: "State saved (slot 1)"
  void error(const QString& text);    // needs the user's attention: "Cannot load ..."

 private:
  void poll();
  void setFastForward(bool on);
  void post(void (Backend::*signal)(const QString&), const std::string& text);

  Session session_;
  SdlGamepads* pads_;
  InputMapper input_;
  QTimer timer_;
  QStringList name_filters_;
  std::deque<Event> pad_events_;
  FrameCopy frame_;
  bool window_active_ = true;
  int slot_ = 1;
  double fps_ = 0;
  u64 fps_serial_ = 0;
  qint64 fps_since_ms_ = 0;
};

}  // namespace emu::frontend
