// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/game_list_model.h"

#include <QDateTime>
#include <QLocale>
#include <QUrl>
#include <algorithm>

namespace emu::frontend {

GameListModel::GameListModel(Library* library, QObject* parent) : QAbstractListModel(parent), library_(library) {
  if (library_) connect(library_, &Library::gamesChanged, this, &GameListModel::reload);
  reload();
}

void GameListModel::reload() {
  all_ = library_ ? library_->games() : QVector<LibraryGame>{};
  refilter();
}

void GameListModel::refilter() {
  QVector<LibraryGame> v;
  const QString needle = search_.trimmed();
  for (const LibraryGame& g : all_) {
    if (g.hidden && !show_hidden_) continue;
    if (favorites_only_ && !g.favorite) continue;
    if (!needle.isEmpty() && !g.title.contains(needle, Qt::CaseInsensitive) &&
        !g.tags.join(' ').contains(needle, Qt::CaseInsensitive) && !g.system_name.contains(needle, Qt::CaseInsensitive))
      continue;
    v.push_back(g);
  }
  auto by_name = [](const LibraryGame& a, const LibraryGame& b) {
    const int c = QString::localeAwareCompare(a.title.toCaseFolded(), b.title.toCaseFolded());
    return c != 0 ? c < 0 : a.path < b.path;
  };
  const int key = sort_;
  std::stable_sort(v.begin(), v.end(), [&](const LibraryGame& a, const LibraryGame& b) {
    if (a.favorite != b.favorite) return a.favorite;
    switch (key) {
      case ByLastPlayed:
        if (a.last_played != b.last_played) return a.last_played > b.last_played;  // never played: last
        break;
      case ByTimePlayed:
        if (a.seconds != b.seconds) return a.seconds > b.seconds;
        break;
      case ByAdded:
        if (a.added != b.added) return a.added > b.added;
        break;
      default:
        break;
    }
    return by_name(a, b);
  });
  // The same games in the same order (play time ticking, a name or box art
  // arriving): update the rows in place. A reset rebuilds every delegate of
  // the library's view, a stall of the interface thread while a game runs.
  const bool same = v.size() == shown_.size() &&
                    std::equal(v.begin(), v.end(), shown_.begin(), [](const LibraryGame& a, const LibraryGame& b) {
                      return a.hash == b.hash && a.path == b.path;
                    });
  if (same) {
    shown_ = std::move(v);
    if (!shown_.isEmpty()) emit dataChanged(index(0), index(static_cast<int>(shown_.size()) - 1));
  } else {
    beginResetModel();
    shown_ = std::move(v);
    endResetModel();
  }
  emit countChanged();  // count, total or hiddenCount may have changed
}

int GameListModel::hiddenCount() const {
  return static_cast<int>(std::count_if(all_.begin(), all_.end(), [](const LibraryGame& g) { return g.hidden; }));
}

int GameListModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant GameListModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= count()) return {};
  const LibraryGame& g = shown_[index.row()];
  switch (role) {
    case HashRole: return g.hash;
    case Qt::DisplayRole:
    case TitleRole: return g.title;
    case TagsRole: return g.tags;
    case SystemRole: return g.system;
    case SystemNameRole: return g.system_name;
    case PathRole: return g.path;
    case SecondsRole: return g.seconds;
    case PlayedTextRole: return playedText(g.seconds);
    case LastPlayedRole: return g.last_played;
    case LastPlayedTextRole: return lastPlayedText(g.last_played, QDateTime::currentSecsSinceEpoch());
    case FavoriteRole: return g.favorite;
    case HiddenRole: return g.hidden;
    case SnapshotRole: {
      if (g.snapshot.isEmpty()) return QString();
      QUrl url = QUrl::fromLocalFile(g.snapshot);
      url.setQuery("v=" + QString::number(g.snapshot_time));  // a new snapshot is a new URL
      return url.toString();
    }
    case BoxartRole: {
      if (g.boxart.isEmpty()) return QString();
      QUrl url = QUrl::fromLocalFile(g.boxart);
      url.setQuery("v=" + QString::number(g.boxart_time));
      return url.toString();
    }
    case DbNameRole: return g.db_name;
    case AchTotalRole: return g.ach_total;
    case AchUnlockedRole: return g.ach_unlocked;
    case AchBadgesRole: return g.ach_badges;
    default: return {};
  }
}

QHash<int, QByteArray> GameListModel::roleNames() const {
  return {{HashRole, "hash"},           {TitleRole, "title"},           {TagsRole, "tags"},
          {SystemRole, "system"},       {SystemNameRole, "systemName"}, {PathRole, "path"},
          {SecondsRole, "seconds"},     {PlayedTextRole, "playedText"}, {LastPlayedRole, "lastPlayed"},
          {LastPlayedTextRole, "lastPlayedText"}, {FavoriteRole, "favorite"}, {HiddenRole, "hidden"},
          {SnapshotRole, "snapshot"},  {BoxartRole, "boxart"},          {DbNameRole, "dbName"},
          {AchTotalRole, "achTotal"},   {AchUnlockedRole, "achUnlocked"}, {AchBadgesRole, "achBadges"}};
}

QVariantMap GameListModel::get(int row) const {
  QVariantMap m;
  if (row < 0 || row >= count()) return m;
  const auto names = roleNames();
  for (auto it = names.begin(); it != names.end(); ++it)
    m.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
  return m;
}

void GameListModel::setSearch(const QString& s) {
  if (s == search_) return;
  search_ = s;
  emit viewChanged();
  refilter();
}

void GameListModel::setSortKey(int key) {
  if (key == sort_ || key < ByName || key > ByAdded) return;
  sort_ = key;
  emit viewChanged();
  refilter();
}

void GameListModel::setFavoritesOnly(bool on) {
  if (on == favorites_only_) return;
  favorites_only_ = on;
  emit viewChanged();
  refilter();
}

void GameListModel::setShowHidden(bool on) {
  if (on == show_hidden_) return;
  show_hidden_ = on;
  emit viewChanged();
  refilter();
}

QString GameListModel::playedText(qint64 seconds) {
  if (seconds <= 0) return QStringLiteral("Not played yet");
  if (seconds < 60) return QStringLiteral("Under a minute");
  const qint64 minutes = seconds / 60, hours = minutes / 60;
  if (hours == 0) return QString::number(minutes) + " min";
  if (hours >= 10 || minutes % 60 == 0) return QString::number(hours) + " h";
  return QString::number(hours) + " h " + QString::number(minutes % 60) + " min";
}

QString GameListModel::lastPlayedText(qint64 when, qint64 now) {
  if (when <= 0) return QStringLiteral("Never");
  const QDate day = QDateTime::fromSecsSinceEpoch(when).date();
  const QDate today = QDateTime::fromSecsSinceEpoch(now).date();
  const qint64 days = day.daysTo(today);
  if (days <= 0) return QStringLiteral("Today");
  if (days == 1) return QStringLiteral("Yesterday");
  if (days < 7) return QString::number(days) + " days ago";
  return QLocale(QLocale::English).toString(day, "d MMM yyyy");
}

}  // namespace emu::frontend
