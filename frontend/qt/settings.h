// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace emu::frontend {

// The shell's remembered choices (window size, scaling, sound, slot, the
// library's sort and filters), in <data_dir>/settings.ini next to the rest of
// Nukora's files rather than in the registry. QML reads and writes by key.
class Settings : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Created by main()")
 public:
  Settings(const QString& file, QObject* parent = nullptr) : QObject(parent), settings_(file, QSettings::IniFormat) {}
  Q_INVOKABLE QVariant value(const QString& key, const QVariant& fallback = {}) const {
    return settings_.value(key, fallback);
  }
  Q_INVOKABLE bool boolValue(const QString& key, bool fallback) const { return settings_.value(key, fallback).toBool(); }
  Q_INVOKABLE int intValue(const QString& key, int fallback) const {
    bool ok = false;
    const int v = settings_.value(key, fallback).toInt(&ok);
    return ok ? v : fallback;
  }
  Q_INVOKABLE void setValue(const QString& key, const QVariant& value) { settings_.setValue(key, value); }
  Q_INVOKABLE void sync() { settings_.sync(); }

 private:
  QSettings settings_;
};

}  // namespace emu::frontend
