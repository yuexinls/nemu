// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include "common/version.h"
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <functional>
#include <vector>

#include "common/console.h"

struct rc_client_t;

#include "frontend/qt/network.h"

namespace emu::frontend {

// RetroAchievements through rcheevos' rc_client, in softcore mode only: an
// emulator RetroAchievements has not approved gets hardcore unlocks turned into
// softcore by the server anyway (hardcore approval needs, among others, six
// months of public availability). Nukora identifies itself as "Nukora/<version>".
//
// Threads: login, game loading, lists and network replies on the GUI thread;
// doFrame() on the emulation thread after every frame (it reads the game's
// memory through the core's mapped memory regions; rc_client locks inside).
// Requests rc_client makes from the emulation thread (unlocks) are handed to
// the GUI thread's network access. Events come back as signals on the GUI thread.
//
// The password goes to RetroAchievements only; afterwards the login token
// (token()) is what is kept, and used at the next start.
class Achievements : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY userChanged)
  Q_PROPERTY(QString userName READ userName NOTIFY userChanged)
  Q_PROPERTY(int score READ score NOTIFY userChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(bool gameActive READ gameActive NOTIFY gameChanged)  // RetroAchievements knows the running game
  Q_PROPERTY(QString gameStatus READ gameStatus NOTIFY gameChanged)  // for people: "3 of 20 unlocked"...
  Q_PROPERTY(int unlockedCount READ unlockedCount NOTIFY progressChanged)
  Q_PROPERTY(int totalCount READ totalCount NOTIFY progressChanged)

 public:
  static constexpr const char* kVersion = kNukoraVersion;  // (common/version.h)
  // The network, replaceable for tests: send `post` (empty: GET) to `url`,
  // then call `done` on the GUI thread with the HTTP status (-2: no answer) and body.
  using Done = std::function<void(int status, const QByteArray& body)>;
  using Transport = std::function<void(const QString& url, const QByteArray& post, const QString& content_type, Done done)>;

  explicit Achievements(QObject* parent = nullptr);
  ~Achievements() override;
  void setTransport(Transport t) { transport_ = std::move(t); }
  void setHost(const QString& host);  // tests: another server name in the URLs
  static QString userAgent();

  bool loggedIn() const;
  QString userName() const;
  int score() const;
  bool busy() const { return busy_; }
  bool gameActive() const { return game_active_; }
  QString gameStatus() const { return game_status_; }
  int unlockedCount() const { return unlocked_; }
  int totalCount() const { return total_; }
  QString token() const;  // to keep for the next start ("" when logged out)
  QString loginName() const;  // the account's user name (userName() is the display name)

  Q_INVOKABLE void login(const QString& user, const QString& password);
  void loginWithToken(const QString& user, const QString& token);
  Q_INVOKABLE void logout();

  // The game's lifecycle (GUI thread). beforeLoad() first: the emulation thread
  // may run the new game before startGame() is called.
  void beforeLoad();
  void loadFailed();  // the previous game goes on: so do its achievements
  void startGame(const QString& system_id, const QString& path, bool modded);
  void stopGame();
  void reset();  // the console was reset, or a state loaded
  void idle();   // while paused: keeps the session alive
  // Every emulated frame, on the emulation thread.
  void doFrame(Console& console);

  // [{id, title, description, points, unlocked, badge, progress}], unlocked first.
  void logAchievements() const;  // (to nukora.log: each achievement and its state)
  Q_INVOKABLE QVariantList achievementList() const;

 signals:
  void userChanged();
  void busyChanged();
  void gameChanged();
  void progressChanged();
  void tokenChanged();               // save token() (logged in or out)
  void loginFailed(const QString& why);
  void message(const QString& text);  // news, for a toast
  // An achievement was earned (for the unlock card; badge: an image URL).
  void unlocked(const QString& title, const QString& description, int points, const QString& badge);

 private:
  struct Region {
    u32 address = 0, size = 0;
    u8* data = nullptr;
  };
  friend struct AchievementsGlue;  // rcheevos' callbacks (achievements.cpp)
  void send(const QString& url, const QByteArray& post, const QString& content_type, Done done);
  void setBusy(bool b);
  void updateProgress();
  void setGame(bool active, const QString& status);

  rc_client_t* client_ = nullptr;
  Network net_;
  Transport transport_;
  bool busy_ = false;
  bool game_active_ = false;
  QString game_status_;
  int unlocked_ = 0, total_ = 0;
  QString system_;
  // Emulation thread:
  std::atomic<bool> frames_on_{false};   // doFrame() does something
  bool has_game_ = false;                // a game was handed to rc_client (GUI thread)
  std::atomic<bool> regions_dirty_{true};
  std::vector<Region> regions_;
  // The console's memory as last seen (pointer, size per region): checked every
  // frame, because a reload (a recording or replay starting from power-on, a
  // restart) builds a new console behind the same Console object, and memory
  // read through stale pointers is freed memory (garbage: false unlocks).
  std::vector<std::pair<const void*, size_t>> seen_;
  std::atomic<bool> nes_mirrors_{false};
  std::atomic<bool> snes_map_{false};  // RetroAchievements' SNES address map (doFrame)
};

}  // namespace emu::frontend
