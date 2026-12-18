// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVector>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

#include "common/core_registry.h"

namespace emu::frontend {

// One game in the library: what the list shows.
struct LibraryGame {
  QString hash;         // SHA-1 of the game without its dump header (CoreEntry::header_size)
  QString system;       // core id: "nes"
  QString system_name;  // "Nintendo Entertainment System"
  QString title;        // from the file name (clean_title)
  QStringList tags;     // "USA", "Rev 1"
  QString path;         // a file of it that exists (the first by path)
  qint64 seconds = 0;   // time played
  qint64 last_played = 0;  // unix seconds; 0 = never
  qint64 added = 0;        // unix seconds
  bool favorite = false;
  bool hidden = false;
  QString snapshot;     // file of its snapshot, or empty
  qint64 snapshot_time = 0;  // when it was taken (ms): a new one is a new URL for QML's image cache
  QString db_name;      // the game database's name ("Legend of Zelda, The (USA)"), if it knows the game
  QString boxart;       // file of its box art, or empty
  int boxart_state = 0; // 0 not looked for, 1 have it, 2 none found
  qint64 boxart_time = 0;  // ms: when box art was got or last looked for
  int ach_total = 0, ach_unlocked = 0;  // RetroAchievements, as last seen in play
  QStringList ach_badges;               // badge URLs of the latest earned (up to kBadgePreview)
};

// The game library: folders of games, identified by content hash, with play
// time, favorites, hidden games and snapshots. SQLite (Qt SQL) in
// <data_dir>/library.sqlite3; snapshots as <data_dir>/snapshots/<hash>.png.
// GUI thread only, except that rescan() works in a background thread and
// reports back through gamesChanged()/scanningChanged().
//
// A file is hashed once and then recognized by path + size + modification
// time; renaming or moving a game keeps its play time (same hash), and copies
// of one game are one entry. A folder that is missing during a scan (an
// unplugged drive) keeps its games until it is back or removed.
class Library : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
  Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
 public:
  struct Identity {
    QString hash, system;
    quint32 crc32 = 0;
  };

  Library(const CoreRegistry& registry, const QString& data_dir, QObject* parent = nullptr);
  ~Library() override;

  // Opens (creating if needed) the database. False and `error` on failure.
  bool open(QString* error = nullptr);
  bool isOpen() const { return open_; }
  QString dataDir() const { return data_dir_; }

  QStringList folders() const;
  Q_INVOKABLE void addFolder(const QString& folder);  // and rescans
  Q_INVOKABLE void addFolderUrl(const QUrl& url) { addFolder(url.toLocalFile()); }
  Q_INVOKABLE void removeFolder(const QString& folder);  // its games leave the list (play time is kept)
  // A folder for people: native separators ("C:\\Games\\NES").
  Q_INVOKABLE static QString displayPath(const QString& path);
  // The folder a file is in, as a URL for Qt.openUrlExternally ("Show in folder").
  Q_INVOKABLE static QUrl folderUrl(const QString& file);

  Q_INVOKABLE void rescan();
  bool scanning() const { return scan_thread_ != nullptr; }
  // For tests: wait for a running scan and apply it.
  void waitForScan();

  QVector<LibraryGame> games() const;  // every game with a file that exists, unsorted
  bool game(const QString& hash, LibraryGame* out) const;

  Q_INVOKABLE void setFavorite(const QString& hash, bool on);
  Q_INVOKABLE void setHidden(const QString& hash, bool on);

  // A game opened from anywhere (Open..., drag and drop): its hash, hashing
  // it if the library has not seen this file as it is now; it joins the list.
  // Empty if no core recognizes it.
  QString recordFile(const QString& path);

  // Play time: a session row, updated as it goes (a crash loses at most the
  // time since the last update).
  qint64 beginSession(const QString& hash);
  void updateSession(qint64 session, qint64 seconds);

  QString snapshotPath(const QString& hash) const;
  QString boxartPath(const QString& hash) const;  // <data_dir>/boxart/<hash>.png
  void setDbName(const QString& hash, const QString& name);
  void setBoxart(const QString& hash, bool found);  // box art written (or none found) for a game

  // Cheats per game: [{id, code, name, enabled}], in the order added.
  Q_INVOKABLE QVariantList cheats(const QString& hash) const;
  Q_INVOKABLE qint64 addCheat(const QString& hash, const QString& code, const QString& name);
  Q_INVOKABLE void setCheatEnabled(qint64 id, bool on);
  Q_INVOKABLE void removeCheat(qint64 id);
  // Mods per game: IPS/BPS patches copied into <data>/mods/<hash>/, applied in
  // list order when the game starts. [{id, file, name, enabled}].
  Q_INVOKABLE QVariantList mods(const QString& hash) const;
  QStringList enabledModFiles(const QString& hash) const;
  Q_INVOKABLE QString addMod(const QString& hash, const QString& file);  // "" or why not
  Q_INVOKABLE QString addModUrl(const QString& hash, const QUrl& url) { return addMod(hash, url.toLocalFile()); }
  Q_INVOKABLE void setModEnabled(qint64 id, bool on);
  Q_INVOKABLE void moveMod(qint64 id, int delta);  // -1 earlier, +1 later
  Q_INVOKABLE void removeMod(qint64 id);           // and deletes Nukora's copy

  // RetroAchievements' list for a game as last seen in play (Achievements::
  // achievementList()'s form), so the library shows it with no game running.
  static constexpr int kBadgePreview = 5;
  void storeAchievements(const QString& hash, const QVariantList& list);
  Q_INVOKABLE QVariantList storedAchievements(const QString& hash) const;
  // Badges are kept as files in <data>/badges/ (downloaded by Metadata after
  // storeAchievements asks for them): the local file's URL when there is one,
  // else `url` itself.
  Q_INVOKABLE QString localBadge(const QString& url) const;
  QString badgeFile(const QString& url) const;
  void badgesSaved() { emit gamesChanged(); }
  void noteSnapshot(const QString& hash);  // a new snapshot was written: the list shows it

  // Hash and system of a game file's contents (any thread).
  static bool identify(const CoreRegistry& registry, const QString& path, Identity* out);

 signals:
  void gamesChanged();
  void foldersChanged();
  void cheatsChanged(const QString& hash);
  void badgesWanted(const QStringList& urls);  // badge images not on disk yet
  void modsChanged(const QString& hash);
  void scanningChanged();
  void scanProgress(int files);

 private:
  struct FileRow {
    QString path, folder, hash, system;
    qint64 size = 0, mtime = 0;
    quint32 crc32 = 0;
  };
  struct ScanResult {
    QStringList folders_seen;  // folders that exist (their missing files are dropped)
    QVector<FileRow> files;
  };
  void finishScan();
  static ScanResult scan(const CoreRegistry& registry, const QStringList& folders, const QHash<QString, FileRow>& known,
                         const QStringList& patterns, std::atomic<bool>& cancel, const std::function<void(int)>& progress);
  void applyScan(const ScanResult& result);
  QString hashOf(const char* table, qint64 id) const;
  void emitFor(const char* table, qint64 id, void (Library::*signal)(const QString&));
  void upsertFile(const FileRow& f);
  void ensureGame(const QString& hash, const QString& system);
  QStringList patterns() const;
  QString systemName(const QString& id) const;

  const CoreRegistry& registry_;
  QString data_dir_;
  QString connection_;
  bool open_ = false;
  std::unique_ptr<std::thread> scan_thread_;
  std::atomic<bool> cancel_{false};
  std::shared_ptr<ScanResult> pending_;  // the worker's result, taken on the GUI thread
  bool rescan_again_ = false;
};

}  // namespace emu::frontend
