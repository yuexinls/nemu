// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <deque>

#include "frontend/qt/library.h"
#include "frontend/qt/network.h"

namespace emu::frontend {

// Names and box art from libretro, for the library:
//  - the game database (libretro-database's No-Intro DAT for each system,
//    downloaded once into <data>/databases/) gives the official name of a game
//    from the library's hash (SHA-1 without the dump header: the DAT's "unh"
//    entries), so titles read "The Legend of Zelda" however the file is named;
//  - box art comes from libretro's thumbnails (thumbnails.libretro.com, else
//    the same collection on GitHub), by that name, else by the file's name, into
//    <data>/boxart/<hash>.png. A game without box art is asked for again after
//    kRetryDays.
// Downloads go one system database / kParallel images at a time, in the
// background, after every library change; nothing is sent but the file names.
// Turned off with setEnabled(false) ("Download names and box art" setting).
class Metadata : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

 public:
  static constexpr int kParallel = 4;
  static constexpr int kRetryDays = 30;
  static constexpr int kDatabaseMaxAgeDays = 90;  // refreshed after this

  // Where to download from (tests point these at local folders).
  struct Sources {
    QString database = "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/";
    QString thumbnails = "https://thumbnails.libretro.com/";
    QString thumbnails_fallback = "https://raw.githubusercontent.com/libretro-thumbnails/";
  };

  Metadata(Library* library, const QString& data_dir, QObject* parent = nullptr);
  Metadata(Library* library, const QString& data_dir, Sources sources, QObject* parent = nullptr);

  bool enabled() const { return enabled_; }
  void setEnabled(bool on);
  bool busy() const { return !queue_.empty() || active_ > 0 || !db_loading_.isEmpty() || !badges_in_flight_.isEmpty(); }

  // libretro's name for a system ("Nintendo - Nintendo Entertainment System"), or "".
  static QString libretroSystem(const QString& system_id);
  // A name as libretro's thumbnail files spell it: &*/:`<>?\|" become _.
  static QString thumbnailName(const QString& name);
  // A DAT's games: SHA-1 (lowercase, of the headerless data) -> name.
  static QHash<QString, QString> parseDat(const QByteArray& dat);
  // For a game whose contents the database does not know (a bad or old dump,
  // GoodTools names): the database name whose title matches the file's
  // ("Star Fox (U) (V1.2) [!]" -> "Star Fox (USA)"), the file's region
  // first, then the plainest. Empty if no title matches.
  static QString guessName(const QStringList& names, const QString& file_base);

  // Look at the library now (it also happens by itself after each change).
  Q_INVOKABLE void refresh();
  // Achievement badges (Library::badgesWanted): saved as Library::badgeFile().
  // Independent of enabled(): they belong to the achievements the user signed in for.
  void fetchBadges(const QStringList& urls);

  // For tests: run until nothing is left to do (or `ms` passed).
  bool waitIdle(int ms = 10000);

 signals:
  void enabledChanged();
  void busyChanged();

 private:
  struct Job {
    QString hash, system, name;
    QStringList urls;  // tried in order until one has the picture
    int links = 0;     // symbolic links followed (a cycle stops at 3)
  };
  void loadDatabase(const QString& system);
  void databaseReady(const QString& system, const QByteArray& dat);
  void pump();
  void fetch(Job job);

  QPointer<Library> library_;
  QString data_dir_;
  Sources sources_;
  Network net_;
  QTimer debounce_;
  bool enabled_ = true;
  QHash<QString, QHash<QString, QString>> names_;  // system -> (sha1 -> name)
  QHash<QString, QStringList> all_names_;          // system -> every name (for guessName)
  QSet<QString> db_loading_, db_failed_;
  std::deque<Job> queue_;
  QSet<QString> queued_;  // hashes waiting or being fetched
  int active_ = 0;
  QSet<QString> badges_in_flight_;
  QTimer badges_saved_;  // one library refresh for a burst of badges
};

}  // namespace emu::frontend
