// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/metadata.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace emu::frontend {

namespace {

constexpr qint64 kDayMs = 24ll * 3600 * 1000;

QUrl join(const QString& base, const QStringList& segments) {
  QByteArray url = base.toUtf8();
  for (int i = 0; i < segments.size(); ++i) {
    if (i) url += '/';
    url += QUrl::toPercentEncoding(segments[i]);
  }
  return QUrl::fromEncoded(url);
}

QNetworkRequest request(const QUrl& url) {
  QNetworkRequest r(url);
  r.setHeader(QNetworkRequest::UserAgentHeader, "Nukora/0.13");
  r.setTransferTimeout(30000);
  return r;
}

}  // namespace

Metadata::Metadata(Library* library, const QString& data_dir, QObject* parent)
    : Metadata(library, data_dir, Sources{}, parent) {}

Metadata::Metadata(Library* library, const QString& data_dir, Sources sources, QObject* parent)
    : QObject(parent), library_(library), data_dir_(data_dir), sources_(std::move(sources)) {
  debounce_.setSingleShot(true);
  debounce_.setInterval(200);  // a scan or a burst of updates: look once
  connect(&debounce_, &QTimer::timeout, this, &Metadata::refresh);
  if (library_) connect(library_, &Library::gamesChanged, &debounce_, qOverload<>(&QTimer::start));
  if (library_) connect(library_, &Library::badgesWanted, this, &Metadata::fetchBadges);
  badges_saved_.setSingleShot(true);
  badges_saved_.setInterval(300);
  connect(&badges_saved_, &QTimer::timeout, this, [this] {
    if (library_) library_->badgesSaved();
  });
}

void Metadata::fetchBadges(const QStringList& urls) {
  for (const QString& url : urls) {
    if (!library_ || badges_in_flight_.contains(url)) continue;
    const QString file = library_->badgeFile(url);
    if (file.isEmpty() || QFileInfo::exists(file)) continue;
    badges_in_flight_.insert(url);
    net_.get(request(QUrl(url)), this, [this, url, file](const Network::Result& r) {
      badges_in_flight_.remove(url);
      const QByteArray data = r.error == QNetworkReply::NoError ? r.data : QByteArray();
      QImage img;
      if (!data.isEmpty() && img.loadFromData(data)) {
        QDir().mkpath(QFileInfo(file).absolutePath());
        QFile f(file + ".part");  // (renamed when complete: never a half-written badge)
        if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size()) {
          f.close();
          QFile::remove(file);
          if (QFile::rename(file + ".part", file)) badges_saved_.start();
        }
      }  // (failures: asked again the next time the game's list is stored)
      emit busyChanged();
    });
  }
  emit busyChanged();
}

void Metadata::setEnabled(bool on) {
  if (on == enabled_) return;
  enabled_ = on;
  if (!on) {
    for (const Job& j : queue_) queued_.remove(j.hash);
    queue_.clear();
  }
  emit enabledChanged();
  emit busyChanged();
  if (on) debounce_.start();
}

QString Metadata::libretroSystem(const QString& system_id) {
  if (system_id == "nes") return QStringLiteral("Nintendo - Nintendo Entertainment System");
  if (system_id == "snes") return QStringLiteral("Nintendo - Super Nintendo Entertainment System");
  return {};  // (the test console has none)
}

QString Metadata::thumbnailName(const QString& name) {
  QString out = name;
  for (QChar& c : out)
    if (QStringLiteral("&*/:`<>?\\|\"").contains(c)) c = '_';
  return out;
}

QHash<QString, QString> Metadata::parseDat(const QByteArray& dat) {
  QHash<QString, QString> out;
  QString game;
  for (const QByteArray& raw : dat.split('\n')) {
    const QByteArray line = raw.trimmed();
    if (line.startsWith("game (")) {
      game.clear();
    } else if (line.startsWith("name \"")) {
      const int end = line.indexOf('"', 6);
      if (end > 6) game = QString::fromUtf8(line.mid(6, end - 6));
    } else if (line.startsWith("rom (") && !game.isEmpty()) {
      const int at = line.indexOf(" sha1 ");
      if (at < 0) continue;
      const QByteArray sha1 = line.mid(at + 6, 40).toLower();
      if (sha1.size() == 40) out.insert(QString::fromLatin1(sha1), game);
    }
  }
  return out;
}

void Metadata::loadDatabase(const QString& system) {
  const QString name = libretroSystem(system);
  if (name.isEmpty() || db_loading_.contains(system) || db_failed_.contains(system)) return;
  const QString file = QDir(data_dir_).filePath("databases/" + name + ".dat");
  const QFileInfo info(file);
  if (info.exists() && info.lastModified().msecsTo(QDateTime::currentDateTime()) < kDatabaseMaxAgeDays * kDayMs) {
    QFile f(file);
    if (f.open(QIODevice::ReadOnly)) {
      databaseReady(system, f.readAll());
      return;
    }
  }
  db_loading_.insert(system);
  emit busyChanged();
  net_.get(request(join(sources_.database, {name + ".dat"})), this, [this, system, file](const Network::Result& r) {
    db_loading_.remove(system);
    QByteArray dat = r.error == QNetworkReply::NoError ? r.data : QByteArray();
    if (dat.contains("clrmamepro")) {
      QDir().mkpath(QFileInfo(file).absolutePath());
      QFile f(file);
      if (f.open(QIODevice::WriteOnly)) f.write(dat);
    } else {
      QFile f(file);  // offline: an old copy is better than none
      dat = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    if (dat.isEmpty()) {
      db_failed_.insert(system);  // (until the next start; box art goes by file names meanwhile)
      qWarning("metadata: no game database for %s (%s)", qPrintable(system), qPrintable(r.error_string));
    }
    databaseReady(system, dat);
    emit busyChanged();
  });
}

namespace {

// A title without its tags, for comparing: "Star Fox (USA) (Rev 2)" -> "starfox".
QString bare_title(const QString& name) {
  QString out;
  for (const QChar c : name) {
    if (c == '(' || c == '[') break;
    if (c.isLetterOrNumber()) out += c.toLower();
  }
  return out;
}

}  // namespace

QString Metadata::guessName(const QStringList& names, const QString& file_base) {
  const QString want = bare_title(file_base);
  if (want.isEmpty()) return {};
  // The file's region, from No-Intro or GoodTools tags.
  const QString tags = file_base.mid(file_base.indexOf('(') < 0 ? file_base.size() : file_base.indexOf('('));
  auto has = [&](std::initializer_list<const char*> keys) {
    for (const char* k : keys)
      if (tags.contains(QLatin1String(k), Qt::CaseInsensitive)) return true;
    return false;
  };
  QString region = has({"(U)", "USA", "(UE)", "(JU)"}) ? "(USA" : has({"(E)", "Europe"}) ? "(Europe" : has({"(J)", "Japan"}) ? "(Japan" : "";
  QString best;
  int best_score = -1;
  for (const QString& n : names) {
    if (bare_title(n) != want) continue;
    int score = 1000 - n.size();  // the plainest (fewest tags) first
    if (!region.isEmpty() && n.contains(region)) score += 10000;
    else if (region.isEmpty() && (n.contains("(USA") || n.contains("(World"))) score += 5000;
    if (n.contains("(Beta") || n.contains("(Proto") || n.contains("(Demo") || n.contains("(Sample")) score -= 3000;
    if (score > best_score) best_score = score, best = n;
  }
  return best;
}

void Metadata::databaseReady(const QString& system, const QByteArray& dat) {
  names_.insert(system, parseDat(dat));
  QStringList all = names_[system].values();
  all.removeDuplicates();
  all_names_.insert(system, all);
  debounce_.start();
}

void Metadata::refresh() {
  if (!enabled_ || !library_) return;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  for (const LibraryGame& g : library_->games()) {
    const QString system = libretroSystem(g.system);
    if (system.isEmpty()) continue;
    if (!names_.contains(g.system)) {
      loadDatabase(g.system);  // then look again
      if (!names_.contains(g.system)) continue;
    }
    const QString official = names_[g.system].value(g.hash);
    if (!official.isEmpty() && g.db_name != official) library_->setDbName(g.hash, official);
    // Not in the database by contents: box art by the closest name to the file's.
    const QString guessed = official.isEmpty() ? guessName(all_names_.value(g.system), QFileInfo(g.path).completeBaseName()) : QString();
    if (queued_.contains(g.hash)) continue;
    if (g.boxart_state == 1 && QFileInfo::exists(g.boxart)) continue;
    if (g.boxart_state == 2 && now - g.boxart_time < kRetryDays * kDayMs) continue;
    Job job{g.hash, g.system,
            !official.isEmpty() ? official : !guessed.isEmpty() ? guessed : QFileInfo(g.path).completeBaseName(), {}};
    const QString file = thumbnailName(job.name) + ".png";
    job.urls << join(sources_.thumbnails, {system, "Named_Boxarts", file}).toString(QUrl::FullyEncoded);
    QString repo = system;
    repo.replace(' ', '_');
    job.urls << join(sources_.thumbnails_fallback, {repo, "master", "Named_Boxarts", file}).toString(QUrl::FullyEncoded);
    queued_.insert(g.hash);
    queue_.push_back(job);
  }
  pump();
  emit busyChanged();
}

void Metadata::pump() {
  while (active_ < kParallel && !queue_.empty()) {
    Job job = queue_.front();
    queue_.pop_front();
    ++active_;
    fetch(job);
  }
}

void Metadata::fetch(Job job) {
  const QUrl url = QUrl::fromEncoded(job.urls.takeFirst().toUtf8());
  net_.get(request(url), this, [this, job, url](const Network::Result& r) mutable {
    const QByteArray data = r.error == QNetworkReply::NoError ? r.data : QByteArray();
    QImage img;
    if (!data.isEmpty() && img.loadFromData(data, "PNG") && library_) {
      const QString path = library_->boxartPath(job.hash);
      QDir().mkpath(QFileInfo(path).absolutePath());
      QFile f(path);
      if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size()) {
        f.close();
        library_->setBoxart(job.hash, true);
      }
    } else if (job.links < 3 && data.size() < 512 && data.trimmed().endsWith(".png") && !data.contains('/')) {
      // A git symbolic link (raw GitHub serves its text): libretro's
      // thumbnails name many revisions as links to the main picture, e.g.
      // "Star Fox (USA) (Rev 2).png" -> "Star Fox (USA).png". Follow it.
      ++job.links;
      const QString target = QString::fromUtf8(data.trimmed());
      QString base = url.toString(QUrl::FullyEncoded);
      base = base.left(base.lastIndexOf('/') + 1);
      job.urls.prepend(base + QString::fromLatin1(QUrl::toPercentEncoding(target)));
      fetch(job);
      return;
    } else if (!job.urls.isEmpty()) {
      fetch(job);  // the next source
      return;
    } else if (library_ && (r.error == QNetworkReply::ContentNotFoundError || r.error == QNetworkReply::NoError)) {
      library_->setBoxart(job.hash, false);  // none anywhere: ask again in kRetryDays
      qInfo("metadata: no box art for \"%s\" (%s)", qPrintable(job.name), qPrintable(job.system));
    }  // (other errors - offline - are retried at the next start)
    --active_;
    queued_.remove(job.hash);
    pump();
    emit busyChanged();
  });
}

bool Metadata::waitIdle(int ms) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (!busy() && !debounce_.isActive() && !badges_saved_.isActive()) return true;
  }
  return false;
}

}  // namespace emu::frontend
