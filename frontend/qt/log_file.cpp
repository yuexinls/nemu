// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/log_file.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>

namespace emu::frontend {

namespace {

QFile* g_log = nullptr;
QMutex g_mutex;
QtMessageHandler g_previous = nullptr;
constexpr qint64 kMaxBytes = 8 << 20;  // (a runaway log stops growing here)

void handler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
  {
    QMutexLocker lock(&g_mutex);
    if (g_log && g_log->size() < kMaxBytes) {
      const char* level = type == QtDebugMsg ? "debug" : type == QtInfoMsg ? "info" : type == QtWarningMsg ? "warning" : "error";
      const QString line = QDateTime::currentDateTime().toString("HH:mm:ss.zzz") + " " + level + ": " + message + "\n";
      g_log->write(line.toUtf8());
      g_log->flush();
    }
  }
  if (g_previous) g_previous(type, context, message);
}

}  // namespace

QString install_log_file(const QString& data_dir) {
  QDir().mkpath(data_dir);
  const QString path = QDir(data_dir).filePath("nukora.log");
  const QString old = QDir(data_dir).filePath("nukora.old.log");
  QFile::remove(old);
  QFile::rename(path, old);
  auto* file = new QFile(path);  // (lives as long as the program)
  if (!file->open(QIODevice::WriteOnly | QIODevice::Text)) {
    delete file;
    return {};
  }
  {
    QMutexLocker lock(&g_mutex);
    g_log = file;
  }
  g_previous = qInstallMessageHandler(handler);
  return path;
}

}  // namespace emu::frontend
