// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/library.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <QSet>

#include "common/patch.h"
#include "frontend/game_title.h"

namespace emu::frontend {

namespace {

constexpr int kSchemaVersion = 1;
constexpr qint64 kMaxGameBytes = 1024ll * 1024 * 1024;  // nothing a supported system runs is near this

qint64 now_s() { return QDateTime::currentSecsSinceEpoch(); }

// A folder as stored: absolute, clean, with '/' (Qt's own separator).
QString clean_folder(const QString& folder) { return QDir::cleanPath(QDir(folder).absolutePath()); }

bool under(const QString& path, const QString& folder) {
  return path.startsWith(folder + '/', Qt::CaseInsensitive) || path.compare(folder, Qt::CaseInsensitive) == 0;
}

}  // namespace

Library::Library(const CoreRegistry& registry, const QString& data_dir, QObject* parent)
    : QObject(parent), registry_(registry), data_dir_(data_dir),
      connection_("nemu_library_" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

Library::~Library() {
  cancel_ = true;
  if (scan_thread_ && scan_thread_->joinable()) scan_thread_->join();
  if (open_) {
    QSqlDatabase::database(connection_).close();
  }
  QSqlDatabase::removeDatabase(connection_);
}

bool Library::open(QString* error) {
  QDir().mkpath(data_dir_);
  QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection_);
  db.setDatabaseName(QDir(data_dir_).filePath("library.sqlite3"));
  if (!db.open()) {
    if (error) *error = "Cannot open the game library: " + db.lastError().text();
    return false;
  }
  QSqlQuery q(db);
  q.exec("PRAGMA user_version");
  const int version = q.next() ? q.value(0).toInt() : 0;
  if (version > kSchemaVersion) {
    if (error) *error = "The game library was made by a newer Nemu.";
    db.close();
    return false;
  }
  if (version < 1) {
    const char* schema[] = {
        "CREATE TABLE IF NOT EXISTS folders (path TEXT PRIMARY KEY)",
        // folder: the library folder it was found in; '' for games opened directly.
        "CREATE TABLE IF NOT EXISTS files (path TEXT PRIMARY KEY, folder TEXT NOT NULL, size INTEGER, "
        "mtime INTEGER, hash TEXT NOT NULL, crc32 INTEGER, system TEXT NOT NULL)",
        "CREATE INDEX IF NOT EXISTS files_hash ON files(hash)",
        "CREATE TABLE IF NOT EXISTS games (hash TEXT PRIMARY KEY, system TEXT NOT NULL, added INTEGER, "
        "favorite INTEGER DEFAULT 0, hidden INTEGER DEFAULT 0, snapshot_time INTEGER DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS sessions (id INTEGER PRIMARY KEY AUTOINCREMENT, hash TEXT NOT NULL, "
        "started INTEGER NOT NULL, seconds INTEGER NOT NULL DEFAULT 0)",
        "CREATE INDEX IF NOT EXISTS sessions_hash ON sessions(hash)",
        "PRAGMA user_version = 1"};
    for (const char* sql : schema)
      if (!q.exec(sql)) {
        if (error) *error = "Cannot set up the game library: " + q.lastError().text();
        db.close();
        return false;
      }
  }
  open_ = true;
  return true;
}

QStringList Library::patterns() const {
  QStringList out;
  for (const CoreEntry& c : registry_.cores())
    for (const std::string& ext : c.info.extensions) out << "*." + QString::fromStdString(ext);
  out.removeDuplicates();
  return out;
}

QString Library::systemName(const QString& id) const {
  const CoreEntry* c = registry_.find(id.toStdString());
  return c ? QString::fromStdString(c->info.name) : id;
}

bool Library::identify(const CoreRegistry& registry, const QString& path, Identity* out) {
  QFile f(path);
  if (f.size() > kMaxGameBytes || !f.open(QIODevice::ReadOnly)) return false;
  const QByteArray data = f.readAll();
  const auto* bytes = reinterpret_cast<const u8*>(data.constData());
  const size_t size = static_cast<size_t>(data.size());
  std::string err;
  const CoreEntry* core = registry.detect(bytes, size, QFileInfo(path).fileName().toStdString(), err);
  if (!core) return false;
  size_t skip = core->header_size ? core->header_size(bytes, size) : 0;
  if (skip > size) skip = size;
  out->system = QString::fromStdString(core->info.id);
  out->hash = QString::fromLatin1(
      QCryptographicHash::hash(data.mid(static_cast<qsizetype>(skip)), QCryptographicHash::Sha1).toHex());
  out->crc32 = crc32(bytes + skip, size - skip);
  return true;
}

QStringList Library::folders() const {
  QStringList out;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.exec("SELECT path FROM folders ORDER BY path");
  while (q.next()) out << q.value(0).toString();
  return out;
}

void Library::addFolder(const QString& folder) {
  if (!open_ || folder.isEmpty()) return;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT OR IGNORE INTO folders(path) VALUES(?)");
  q.addBindValue(clean_folder(folder));
  q.exec();
  emit foldersChanged();
  rescan();
}

void Library::removeFolder(const QString& folder) {
  if (!open_) return;
  const QString f = clean_folder(folder);
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("DELETE FROM folders WHERE path = ?");
  q.addBindValue(f);
  q.exec();
  q.prepare("DELETE FROM files WHERE folder = ?");
  q.addBindValue(f);
  q.exec();
  emit foldersChanged();
  emit gamesChanged();
}

QString Library::displayPath(const QString& path) { return QDir::toNativeSeparators(path); }

QUrl Library::folderUrl(const QString& file) { return QUrl::fromLocalFile(QFileInfo(file).absolutePath()); }

void Library::rescan() {
  if (!open_) return;
  if (scan_thread_) {  // already scanning: once more afterwards (a folder was just added)
    rescan_again_ = true;
    return;
  }
  QHash<QString, FileRow> known;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.exec("SELECT path, folder, size, mtime, hash, crc32, system FROM files");
  while (q.next()) {
    FileRow r{q.value(0).toString(), q.value(1).toString(), q.value(4).toString(), q.value(6).toString(),
              q.value(2).toLongLong(), q.value(3).toLongLong(), static_cast<quint32>(q.value(5).toLongLong())};
    known.insert(r.path, r);
  }
  const QStringList folder_list = folders(), pats = patterns();
  cancel_ = false;
  auto result = std::make_shared<ScanResult>();
  pending_ = result;
  scan_thread_ = std::make_unique<std::thread>([this, folder_list, pats, known, result] {
    *result = scan(registry_, folder_list, known, pats, cancel_, [this](int n) {
      QMetaObject::invokeMethod(this, [this, n] { emit scanProgress(n); }, Qt::QueuedConnection);
    });
    QMetaObject::invokeMethod(this, &Library::finishScan, Qt::QueuedConnection);
  });
  emit scanningChanged();
}

void Library::finishScan() {
  if (!scan_thread_) return;  // already finished by waitForScan()
  scan_thread_->join();
  scan_thread_.reset();
  std::shared_ptr<ScanResult> result = std::move(pending_);
  if (result && !cancel_) applyScan(*result);
  emit scanningChanged();
  if (rescan_again_) {
    rescan_again_ = false;
    rescan();
  }
}

void Library::waitForScan() {
  while (scan_thread_) finishScan();
}

Library::ScanResult Library::scan(const CoreRegistry& registry, const QStringList& folders,
                                  const QHash<QString, FileRow>& known, const QStringList& patterns,
                                  std::atomic<bool>& cancel, const std::function<void(int)>& progress) {
  ScanResult out;
  int seen = 0;
  for (const QString& folder : folders) {
    if (!QFileInfo(folder).isDir()) continue;  // offline: keep what we know
    out.folders_seen << folder;
    QDirIterator it(folder, patterns, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext() && !cancel) {
      const QString path = QDir::cleanPath(it.next());
      const QFileInfo info = it.fileInfo();
      FileRow row;
      row.path = path;
      row.folder = folder;
      row.size = info.size();
      row.mtime = info.lastModified().toMSecsSinceEpoch();
      const auto k = known.find(path);
      if (k != known.end() && k->size == row.size && k->mtime == row.mtime && !k->hash.isEmpty()) {
        row.hash = k->hash;  // unchanged: no need to read it again
        row.system = k->system;
        row.crc32 = k->crc32;
      } else {
        Identity id;
        if (!identify(registry, path, &id)) continue;  // not a game any core runs
        row.hash = id.hash;
        row.system = id.system;
        row.crc32 = id.crc32;
      }
      out.files.push_back(row);
      if (++seen % 25 == 0 && progress) progress(seen);
    }
  }
  return out;
}

void Library::upsertFile(const FileRow& f) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT OR REPLACE INTO files(path, folder, size, mtime, hash, crc32, system) VALUES(?,?,?,?,?,?,?)");
  q.addBindValue(f.path);
  q.addBindValue(f.folder.isNull() ? QString::fromUtf8("") : f.folder);  // a null QString would bind as NULL
  q.addBindValue(f.size);
  q.addBindValue(f.mtime);
  q.addBindValue(f.hash);
  q.addBindValue(static_cast<qint64>(f.crc32));
  q.addBindValue(f.system);
  if (!q.exec()) qWarning("library: cannot record %s: %s", qPrintable(f.path), qPrintable(q.lastError().text()));
  ensureGame(f.hash, f.system);
}

void Library::ensureGame(const QString& hash, const QString& system) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT OR IGNORE INTO games(hash, system, added) VALUES(?,?,?)");
  q.addBindValue(hash);
  q.addBindValue(system);
  q.addBindValue(now_s());
  q.exec();
}

void Library::applyScan(const ScanResult& result) {
  QSqlDatabase db = QSqlDatabase::database(connection_);
  db.transaction();
  QSet<QString> found;
  for (const FileRow& f : result.files) found.insert(f.path);
  // Files gone from folders that were there to look at; files of folders that
  // are no longer in the list; opened files that no longer exist.
  QSqlQuery q(db);
  q.exec("SELECT path, folder FROM files");
  QStringList drop;
  const QStringList current = folders();
  while (q.next()) {
    const QString path = q.value(0).toString(), folder = q.value(1).toString();
    if (folder.isEmpty()) {
      if (!QFileInfo::exists(path)) drop << path;
    } else if (!current.contains(folder)) {
      drop << path;
    } else if (result.folders_seen.contains(folder) && !found.contains(path)) {
      drop << path;
    }
  }
  QSqlQuery del(db);
  del.prepare("DELETE FROM files WHERE path = ?");
  for (const QString& p : drop) {
    del.addBindValue(p);
    del.exec();
  }
  for (const FileRow& f : result.files)
    if (current.contains(f.folder)) upsertFile(f);  // (a folder removed during the scan stays removed)
  db.commit();
  emit gamesChanged();
}

QVector<LibraryGame> Library::games() const {
  QVector<LibraryGame> out;
  if (!open_) return out;
  QSqlDatabase db = QSqlDatabase::database(connection_);
  // Time played and last played per game.
  QHash<QString, QPair<qint64, qint64>> played;
  QSqlQuery s(db);
  s.exec("SELECT hash, SUM(seconds), MAX(started + seconds) FROM sessions WHERE seconds > 0 GROUP BY hash");
  while (s.next()) played.insert(s.value(0).toString(), {s.value(1).toLongLong(), s.value(2).toLongLong()});
  QSqlQuery q(db);
  q.exec("SELECT g.hash, g.system, g.added, g.favorite, g.hidden, g.snapshot_time, MIN(f.path) "
         "FROM games g JOIN files f ON f.hash = g.hash GROUP BY g.hash");
  while (q.next()) {
    LibraryGame g;
    g.hash = q.value(0).toString();
    g.system = q.value(1).toString();
    g.system_name = systemName(g.system);
    g.added = q.value(2).toLongLong();
    g.favorite = q.value(3).toBool();
    g.hidden = q.value(4).toBool();
    g.path = q.value(6).toString();
    g.snapshot_time = q.value(5).toLongLong();
    if (g.snapshot_time > 0) g.snapshot = snapshotPath(g.hash);
    const GameTitle t = clean_title(QFileInfo(g.path).completeBaseName().toStdString());
    g.title = QString::fromStdString(t.title);
    for (const std::string& tag : t.tags) g.tags << QString::fromStdString(tag);
    const auto p = played.find(g.hash);
    if (p != played.end()) {
      g.seconds = p->first;
      g.last_played = p->second;
    }
    out.push_back(g);
  }
  return out;
}

bool Library::game(const QString& hash, LibraryGame* out) const {
  for (const LibraryGame& g : games())
    if (g.hash == hash) {
      *out = g;
      return true;
    }
  return false;
}

void Library::setFavorite(const QString& hash, bool on) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE games SET favorite = ? WHERE hash = ?");
  q.addBindValue(on ? 1 : 0);
  q.addBindValue(hash);
  q.exec();
  emit gamesChanged();
}

void Library::setHidden(const QString& hash, bool on) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE games SET hidden = ? WHERE hash = ?");
  q.addBindValue(on ? 1 : 0);
  q.addBindValue(hash);
  q.exec();
  emit gamesChanged();
}

QString Library::recordFile(const QString& file) {
  if (!open_) return {};
  const QFileInfo info(file);
  const QString path = QDir::cleanPath(info.absoluteFilePath());
  FileRow row;
  row.path = path;
  row.size = info.size();
  row.mtime = info.lastModified().toMSecsSinceEpoch();
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("SELECT folder, size, mtime, hash, crc32, system FROM files WHERE path = ?");
  q.addBindValue(path);
  q.exec();
  if (q.next() && q.value(1).toLongLong() == row.size && q.value(2).toLongLong() == row.mtime)
    return q.value(3).toString();  // known as it is
  // New or changed: identify it. It belongs to a library folder if it is in one.
  Identity id;
  if (!identify(registry_, path, &id)) return {};
  row.hash = id.hash;
  row.system = id.system;
  row.crc32 = id.crc32;
  for (const QString& f : folders())
    if (under(path, f)) row.folder = f;
  upsertFile(row);
  emit gamesChanged();
  return row.hash;
}

qint64 Library::beginSession(const QString& hash) {
  if (!open_ || hash.isEmpty()) return 0;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT INTO sessions(hash, started, seconds) VALUES(?,?,0)");
  q.addBindValue(hash);
  q.addBindValue(now_s());
  if (!q.exec()) return 0;
  return q.lastInsertId().toLongLong();
}

void Library::updateSession(qint64 session, qint64 seconds) {
  if (!open_ || session <= 0) return;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE sessions SET seconds = ? WHERE id = ?");
  q.addBindValue(seconds);
  q.addBindValue(session);
  q.exec();
  emit gamesChanged();
}

QString Library::snapshotPath(const QString& hash) const {
  return QDir(data_dir_).filePath("snapshots/" + hash + ".png");
}

void Library::noteSnapshot(const QString& hash) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE games SET snapshot_time = ? WHERE hash = ?");
  q.addBindValue(QDateTime::currentMSecsSinceEpoch());
  q.addBindValue(hash);
  q.exec();
  emit gamesChanged();
}

}  // namespace emu::frontend
