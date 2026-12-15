// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkRequest>
#include <QQmlNetworkAccessManagerFactory>
#include <QString>

namespace emu::frontend {

// The network QML's images use (achievement badges): answers from a disk
// cache in <data>/cache/network when it has them, so badges show offline and
// are fetched once.
class CachingNetworkFactory : public QQmlNetworkAccessManagerFactory {
 public:
  explicit CachingNetworkFactory(QString cache_dir) : dir_(std::move(cache_dir)) {}
  QNetworkAccessManager* create(QObject* parent) override {
    auto* nam = new Manager(parent);
    auto* cache = new QNetworkDiskCache(nam);
    cache->setCacheDirectory(dir_);
    cache->setMaximumCacheSize(200ll * 1024 * 1024);
    nam->setCache(cache);
    return nam;
  }

 private:
  class Manager : public QNetworkAccessManager {
   public:
    using QNetworkAccessManager::QNetworkAccessManager;

   protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& request, QIODevice* data) override {
      QNetworkRequest r(request);
      r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
      r.setHeader(QNetworkRequest::UserAgentHeader, "Nemu/0.13");
      return QNetworkAccessManager::createRequest(op, r, data);
    }
  };
  QString dir_;
};

}  // namespace emu::frontend
