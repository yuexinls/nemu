// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace emu::frontend {

// Every screenshot in <data>/screenshots/<system>/ (PNG, and BMPs from before
// M13), newest first, for the screenshots page.
class ScreenshotModel : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
  Q_PROPERTY(int count READ count NOTIFY countChanged)

 public:
  enum Role { UrlRole = Qt::UserRole + 1, PathRole, TitleRole, SystemRole, TimeTextRole };
  explicit ScreenshotModel(const QString& data_dir, QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  int count() const { return static_cast<int>(shots_.size()); }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE bool copyImage(const QString& path) const;  // to the clipboard, to paste anywhere
  Q_INVOKABLE bool remove(const QString& path);
  Q_INVOKABLE static QUrl folderUrl(const QString& path);

 signals:
  void countChanged();

 private:
  struct Shot {
    QString path, title, system;
    QDateTime time;
  };
  QString dir_;
  QVector<Shot> shots_;
};

}  // namespace emu::frontend
