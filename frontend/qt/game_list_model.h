// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QAbstractListModel>
#include <QPointer>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include "frontend/qt/library.h"

namespace emu::frontend {

// The library as QML's list sees it: searched, filtered and sorted. Favorites
// come first in every order. Rebuilt from the Library whenever it changes.
class GameListModel : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY viewChanged)
  Q_PROPERTY(int sortKey READ sortKey WRITE setSortKey NOTIFY viewChanged)
  Q_PROPERTY(bool favoritesOnly READ favoritesOnly WRITE setFavoritesOnly NOTIFY viewChanged)
  Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY viewChanged)
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  Q_PROPERTY(int total READ total NOTIFY countChanged)        // games in the library, before filters
  Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY countChanged)

 public:
  enum SortKey { ByName, ByLastPlayed, ByTimePlayed, ByAdded };
  Q_ENUM(SortKey)
  enum Role {
    HashRole = Qt::UserRole + 1, TitleRole, TagsRole, SystemRole, SystemNameRole, PathRole, SecondsRole,
    PlayedTextRole, LastPlayedRole, LastPlayedTextRole, FavoriteRole, HiddenRole, SnapshotRole, BoxartRole,
    DbNameRole, AchTotalRole, AchUnlockedRole, AchBadgesRole
  };

  explicit GameListModel(Library* library, QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  QString search() const { return search_; }
  void setSearch(const QString& s);
  int sortKey() const { return sort_; }
  void setSortKey(int key);
  bool favoritesOnly() const { return favorites_only_; }
  void setFavoritesOnly(bool on);
  bool showHidden() const { return show_hidden_; }
  void setShowHidden(bool on);
  int count() const { return static_cast<int>(shown_.size()); }
  int total() const { return static_cast<int>(all_.size()); }
  int hiddenCount() const;

  Q_INVOKABLE QVariantMap get(int row) const;  // every role by name, for menus

  // "3 h 12 min", "45 min", "Under a minute", "Not played yet".
  static QString playedText(qint64 seconds);
  // "Today", "Yesterday", "3 days ago", "12 Dec 2026", "Never".
  static QString lastPlayedText(qint64 when, qint64 now);

 signals:
  void viewChanged();
  void countChanged();

 private:
  void reload();   // from the library
  void refilter(); // search, filters, order

  QPointer<Library> library_;
  QVector<LibraryGame> all_, shown_;
  QString search_;
  int sort_ = ByName;
  bool favorites_only_ = false;
  bool show_hidden_ = false;
};

}  // namespace emu::frontend
