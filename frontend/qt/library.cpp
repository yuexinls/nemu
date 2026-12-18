// Copyright (c) 2026 Nukora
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

constexpr int kSchemaVersion = 5;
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
      connection_("nukora_library_" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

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
  // Write-ahead log, synced at checkpoints: a commit (play time every 30 s, an
  // unlock) no longer waits for the disk on the interface thread.
  q.exec("PRAGMA journal_mode = WAL");
  q.exec("PRAGMA synchronous = NORMAL");
  q.exec("PRAGMA user_version");
  const int version = q.next() ? q.value(0).toInt() : 0;
  if (version > kSchemaVersion) {
    if (error) *error = "The game library was made by a newer Nukora.";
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
  if (version < 2) {  // M13: official names and box art
    const char* v2[] = {"ALTER TABLE games ADD COLUMN db_name TEXT",
                        "ALTER TABLE games ADD COLUMN boxart_state INTEGER DEFAULT 0",  // 0 unknown, 1 have, 2 none
                        "ALTER TABLE games ADD COLUMN boxart_time INTEGER DEFAULT 0",   // ms: when it was got or looked for
                        "PRAGMA user_version = 2"};
    for (const char* sql : v2)
      if (!q.exec(sql)) {
        if (error) *error = "Cannot update the game library: " + q.lastError().text();
        db.close();
        return false;
      }
  }
  if (version < 3) {  // M13: cheats and mods per game
    const char* v3[] = {
        "CREATE TABLE IF NOT EXISTS cheats (id INTEGER PRIMARY KEY AUTOINCREMENT, hash TEXT NOT NULL, "
        "code TEXT NOT NULL, name TEXT, enabled INTEGER DEFAULT 1)",
        "CREATE TABLE IF NOT EXISTS mods (id INTEGER PRIMARY KEY AUTOINCREMENT, hash TEXT NOT NULL, "
        "file TEXT NOT NULL, enabled INTEGER DEFAULT 1, position INTEGER DEFAULT 0)",
        "PRAGMA user_version = 3"};
    for (const char* sql : v3)
      if (!q.exec(sql)) {
        if (error) *error = "Cannot update the game library: " + q.lastError().text();
        db.close();
        return false;
      }
  }
  if (version < 4) {  // achievements seen per game, for the library (RetroAchievements' list, kept)
    const char* v4[] = {
        "CREATE TABLE IF NOT EXISTS ra_achievements (hash TEXT NOT NULL, id INTEGER NOT NULL, title TEXT, "
        "description TEXT, points INTEGER, badge_unlocked TEXT, badge_locked TEXT, unlocked INTEGER, "
        "unlock_time INTEGER, position INTEGER, PRIMARY KEY(hash, id))",
        "PRAGMA user_version = 4"};
    for (const char* sql : v4)
      if (!q.exec(sql)) {
        if (error) *error = "Cannot update the game library: " + q.lastError().text();
        db.close();
        return false;
      }
  }
  if (version < 5) {  // M20: box art also by a matching title: look again for games that had none
    const char* v5[] = {"UPDATE games SET boxart_state = 0 WHERE boxart_state = 2", "PRAGMA user_version = 5"};
    for (const char* sql : v5)
      if (!q.exec(sql)) {
        if (error) *error = "Cannot update the game library: " + q.lastError().text();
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
  // Achievements: counts, and the badges of the latest earned (kBadgePreview per game).
  QHash<QString, QPair<int, int>> ach;  // hash -> (total, unlocked)
  QHash<QString, QStringList> badges;
  QSqlQuery a(db);
  a.exec("SELECT hash, COUNT(*), SUM(unlocked) FROM ra_achievements GROUP BY hash");
  while (a.next()) ach.insert(a.value(0).toString(), {a.value(1).toInt(), a.value(2).toInt()});
  a.exec("SELECT hash, badge_unlocked FROM ra_achievements WHERE unlocked = 1 ORDER BY unlock_time DESC, position");
  while (a.next()) {
    QStringList& list = badges[a.value(0).toString()];
    if (list.size() < kBadgePreview) list << localBadge(a.value(1).toString());
  }
  QSqlQuery q(db);
  q.exec("SELECT g.hash, g.system, g.added, g.favorite, g.hidden, g.snapshot_time, MIN(f.path), "
         "g.db_name, g.boxart_state, g.boxart_time "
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
    g.db_name = q.value(7).toString();
    g.boxart_state = q.value(8).toInt();
    g.boxart_time = q.value(9).toLongLong();
    if (g.boxart_state == 1) g.boxart = boxartPath(g.hash);
    // The official name when the game database knows the game; else the file's.
    const GameTitle t = clean_title(
        (g.db_name.isEmpty() ? QFileInfo(g.path).completeBaseName() : g.db_name).toStdString());
    g.title = QString::fromStdString(t.title);
    for (const std::string& tag : t.tags) g.tags << QString::fromStdString(tag);
    const auto counts = ach.value(g.hash);
    g.ach_total = counts.first;
    g.ach_unlocked = counts.second;
    g.ach_badges = badges.value(g.hash);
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

// ---- achievements, as last seen -------------------------------------------------

void Library::storeAchievements(const QString& hash, const QVariantList& list) {
  if (!open_ || hash.isEmpty()) return;
  QSqlDatabase db = QSqlDatabase::database(connection_);
  db.transaction();
  QSqlQuery q(db);
  q.prepare("DELETE FROM ra_achievements WHERE hash = ?");
  q.addBindValue(hash);
  q.exec();
  q.prepare("INSERT INTO ra_achievements VALUES(?,?,?,?,?,?,?,?,?,?)");
  int position = 0;
  for (const QVariant& v : list) {
    const QVariantMap m = v.toMap();
    q.addBindValue(hash);
    q.addBindValue(m.value("id"));
    q.addBindValue(m.value("title").toString());
    q.addBindValue(m.value("description").toString());
    q.addBindValue(m.value("points").toInt());
    q.addBindValue(m.value("badgeUnlocked").toString());
    q.addBindValue(m.value("badgeLocked").toString());
    q.addBindValue(m.value("unlocked").toBool() ? 1 : 0);
    q.addBindValue(m.value("unlockTime").toLongLong());
    q.addBindValue(position++);
    q.exec();
  }
  db.commit();
  emit gamesChanged();
  QStringList wanted;
  for (const QVariant& v : list)
    for (const char* key : {"badgeUnlocked", "badgeLocked"}) {
      const QString url = v.toMap().value(key).toString();
      if (!url.isEmpty() && !QFileInfo::exists(badgeFile(url)) && !wanted.contains(url)) wanted << url;
    }
  if (!wanted.isEmpty()) emit badgesWanted(wanted);
}

QString Library::badgeFile(const QString& url) const {
  const QString name = QUrl(url).fileName();
  return name.isEmpty() ? QString() : QDir(data_dir_).filePath("badges/" + name);
}

QString Library::localBadge(const QString& url) const {
  if (url.isEmpty()) return url;
  const QString file = badgeFile(url);
  return !file.isEmpty() && QFileInfo::exists(file) ? QUrl::fromLocalFile(file).toString() : url;
}

QVariantList Library::storedAchievements(const QString& hash) const {
  QVariantList out;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("SELECT id, title, description, points, badge_unlocked, badge_locked, unlocked, unlock_time "
            "FROM ra_achievements WHERE hash = ? ORDER BY unlocked DESC, unlock_time DESC, position");
  q.addBindValue(hash);
  q.exec();
  while (q.next()) {
    const bool unlocked = q.value(6).toBool();
    out << QVariantMap{{"id", q.value(0)},
                       {"title", q.value(1)},
                       {"description", q.value(2)},
                       {"points", q.value(3)},
                       {"badge", localBadge((unlocked ? q.value(4) : q.value(5)).toString())},
                       {"unlocked", unlocked},
                       {"unlockTime", q.value(7)},
                       {"progress", QString()}};
  }
  return out;
}

// ---- cheats and mods -----------------------------------------------------------

QVariantList Library::cheats(const QString& hash) const {
  QVariantList out;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("SELECT id, code, name, enabled FROM cheats WHERE hash = ? ORDER BY id");
  q.addBindValue(hash);
  q.exec();
  while (q.next())
    out << QVariantMap{{"id", q.value(0)}, {"code", q.value(1)}, {"name", q.value(2)}, {"enabled", q.value(3).toBool()}};
  return out;
}

qint64 Library::addCheat(const QString& hash, const QString& code, const QString& name) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT INTO cheats(hash, code, name, enabled) VALUES(?,?,?,1)");
  q.addBindValue(hash);
  q.addBindValue(code.trimmed());
  q.addBindValue(name.trimmed().isNull() ? QString::fromUtf8("") : name.trimmed());
  if (!q.exec()) return 0;
  emit cheatsChanged(hash);
  return q.lastInsertId().toLongLong();
}

void Library::setCheatEnabled(qint64 id, bool on) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE cheats SET enabled = ? WHERE id = ?");
  q.addBindValue(on ? 1 : 0);
  q.addBindValue(id);
  q.exec();
  emitFor("cheats", id, &Library::cheatsChanged);
}

void Library::removeCheat(qint64 id) {
  const QString hash = hashOf("cheats", id);
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("DELETE FROM cheats WHERE id = ?");
  q.addBindValue(id);
  q.exec();
  if (!hash.isEmpty()) emit cheatsChanged(hash);
}

QVariantList Library::mods(const QString& hash) const {
  QVariantList out;
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("SELECT id, file, enabled FROM mods WHERE hash = ? ORDER BY position, id");
  q.addBindValue(hash);
  q.exec();
  while (q.next())
    out << QVariantMap{{"id", q.value(0)},
                       {"file", q.value(1)},
                       {"name", QFileInfo(q.value(1).toString()).fileName()},
                       {"enabled", q.value(2).toBool()}};
  return out;
}

QStringList Library::enabledModFiles(const QString& hash) const {
  QStringList out;
  for (const QVariant& m : mods(hash))
    if (m.toMap().value("enabled").toBool()) out << m.toMap().value("file").toString();
  return out;
}

QString Library::addMod(const QString& hash, const QString& source) {
  const QFileInfo src(source);
  const QString suffix = src.suffix().toLower();
  if (hash.isEmpty() || (suffix != "ips" && suffix != "bps")) return "Mods are IPS or BPS patches (.ips, .bps)";
  if (!src.isFile()) return "Cannot open " + src.fileName();
  const QString dir = QDir(data_dir_).filePath("mods/" + hash);
  QDir().mkpath(dir);
  QString target = QDir(dir).filePath(src.fileName());
  for (int n = 2; QFileInfo::exists(target); ++n)  // a second patch of the same name
    target = QDir(dir).filePath(src.completeBaseName() + " (" + QString::number(n) + ")." + src.suffix());
  if (!QFile::copy(src.absoluteFilePath(), target)) return "Cannot copy " + src.fileName() + " into Nukora's data folder";
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("INSERT INTO mods(hash, file, enabled, position) "
            "VALUES(?, ?, 1, (SELECT IFNULL(MAX(position), 0) + 1 FROM mods WHERE hash = ?))");
  q.addBindValue(hash);
  q.addBindValue(target);
  q.addBindValue(hash);
  q.exec();
  emit modsChanged(hash);
  return {};
}

void Library::setModEnabled(qint64 id, bool on) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE mods SET enabled = ? WHERE id = ?");
  q.addBindValue(on ? 1 : 0);
  q.addBindValue(id);
  q.exec();
  emitFor("mods", id, &Library::modsChanged);
}

void Library::moveMod(qint64 id, int delta) {
  const QString hash = hashOf("mods", id);
  if (hash.isEmpty()) return;
  QVariantList list = mods(hash);
  int at = -1;
  for (int i = 0; i < list.size(); ++i)
    if (list[i].toMap().value("id").toLongLong() == id) at = i;
  const int to = at + delta;
  if (at < 0 || to < 0 || to >= list.size()) return;
  list.move(at, to);
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE mods SET position = ? WHERE id = ?");
  for (int i = 0; i < list.size(); ++i) {
    q.addBindValue(i + 1);
    q.addBindValue(list[i].toMap().value("id"));
    q.exec();
  }
  emit modsChanged(hash);
}

void Library::removeMod(qint64 id) {
  const QString hash = hashOf("mods", id);
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("SELECT file FROM mods WHERE id = ?");
  q.addBindValue(id);
  q.exec();
  if (q.next()) QFile::remove(q.value(0).toString());  // (our own copy)
  q.prepare("DELETE FROM mods WHERE id = ?");
  q.addBindValue(id);
  q.exec();
  if (!hash.isEmpty()) emit modsChanged(hash);
}

QString Library::hashOf(const char* table, qint64 id) const {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare(QString("SELECT hash FROM %1 WHERE id = ?").arg(QLatin1String(table)));
  q.addBindValue(id);
  q.exec();
  return q.next() ? q.value(0).toString() : QString();
}

void Library::emitFor(const char* table, qint64 id, void (Library::*signal)(const QString&)) {
  const QString hash = hashOf(table, id);
  if (!hash.isEmpty()) emit (this->*signal)(hash);
}

QString Library::boxartPath(const QString& hash) const {
  return QDir(data_dir_).filePath("boxart/" + hash + ".png");
}

void Library::setDbName(const QString& hash, const QString& name) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE games SET db_name = ? WHERE hash = ? AND IFNULL(db_name, '') <> ?");
  q.addBindValue(name);
  q.addBindValue(hash);
  q.addBindValue(name);
  q.exec();
  if (q.numRowsAffected() > 0) emit gamesChanged();
}

void Library::setBoxart(const QString& hash, bool found) {
  QSqlQuery q(QSqlDatabase::database(connection_));
  q.prepare("UPDATE games SET boxart_state = ?, boxart_time = ? WHERE hash = ?");
  q.addBindValue(found ? 1 : 2);
  q.addBindValue(QDateTime::currentMSecsSinceEpoch());
  q.addBindValue(hash);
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
