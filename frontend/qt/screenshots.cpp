// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/screenshots.h"

#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QRegularExpression>
#include <algorithm>

#include "frontend/game_title.h"

namespace emu::frontend {

ScreenshotModel::ScreenshotModel(const QString& data_dir, QObject* parent)
    : QAbstractListModel(parent), dir_(QDir(data_dir).filePath("screenshots")) {
  refresh();
}

void ScreenshotModel::refresh() {
  QVector<Shot> shots;
  static const QRegularExpression counter("_\\d{3,}$");  // "Zelda_002" -> "Zelda"
  QDirIterator it(dir_, {"*.png", "*.bmp"}, QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    const QFileInfo info(it.next());
    QString stem = info.completeBaseName();
    stem.remove(counter);
    const QString system = QDir(dir_).relativeFilePath(info.absolutePath()).section('/', 0, 0);
    shots.push_back({info.absoluteFilePath(), QString::fromStdString(clean_title(stem.toStdString()).title),
                     system == "." ? QString() : system.toUpper(), info.lastModified()});
  }
  std::sort(shots.begin(), shots.end(), [](const Shot& a, const Shot& b) {
    return a.time != b.time ? a.time > b.time : a.path > b.path;
  });
  beginResetModel();
  shots_ = std::move(shots);
  endResetModel();
  emit countChanged();
}

int ScreenshotModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant ScreenshotModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= count()) return {};
  const Shot& s = shots_[index.row()];
  switch (role) {
    case UrlRole: return QUrl::fromLocalFile(s.path).toString() + "?t=" + QString::number(s.time.toMSecsSinceEpoch());
    case PathRole: return s.path;
    case TitleRole: return s.title;
    case SystemRole: return s.system;
    case TimeTextRole: return QLocale(QLocale::English).toString(s.time, "d MMM yyyy, HH:mm");
    default: return {};
  }
}

QHash<int, QByteArray> ScreenshotModel::roleNames() const {
  return {{UrlRole, "url"}, {PathRole, "path"}, {TitleRole, "title"}, {SystemRole, "system"}, {TimeTextRole, "timeText"}};
}

bool ScreenshotModel::copyImage(const QString& path) const {
  const QImage img(path);
  if (img.isNull() || !QGuiApplication::clipboard()) return false;
  QGuiApplication::clipboard()->setImage(img);
  return true;
}

bool ScreenshotModel::remove(const QString& path) {
  if (!QFileInfo(path).absoluteFilePath().startsWith(QDir(dir_).absolutePath() + '/')) return false;  // ours only
  const bool ok = QFile::remove(path);
  refresh();
  return ok;
}

QUrl ScreenshotModel::folderUrl(const QString& path) { return QUrl::fromLocalFile(QFileInfo(path).absolutePath()); }

}  // namespace emu::frontend
