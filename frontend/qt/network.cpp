// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/network.h"

#include <QNetworkAccessManager>
#include <QPointer>

namespace emu::frontend {

Network::Network() : worker_(new QObject) {
  thread_.setObjectName(QStringLiteral("nukora-network"));
  worker_->moveToThread(&thread_);
  QObject::connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  thread_.start();
}

Network::~Network() {
  *alive_ = false;  // (answers already on their way are dropped too)
  thread_.quit();
  thread_.wait();  // (deleteLater ran on the way out: the manager and its replies are gone)
}

void Network::send(const QNetworkRequest& request, const QByteArray& post, QObject* context, Done done) {
  QPointer<QObject> ctx(context);
  QObject* worker = worker_;
  QMetaObject::invokeMethod(worker, [worker, request, post, ctx, alive = alive_, done = std::move(done)] {
    // One manager for the thread, made on it (so it is the thread's own).
    auto* net = worker->findChild<QNetworkAccessManager*>();
    if (!net) net = new QNetworkAccessManager(worker);
    QNetworkReply* reply = post.isEmpty() ? net->get(request) : net->post(request, post);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, ctx, alive, done] {
      reply->deleteLater();
      Result r;
      const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
      r.status = status.isValid() ? status.toInt() : 0;
      r.error = reply->error();
      r.error_string = reply->errorString();
      r.data = reply->readAll();
      if (*alive && ctx) {  // (an event for an object that is deleted meanwhile is dropped with it)
        QMetaObject::invokeMethod(ctx.data(), [r = std::move(r), alive, done] {
          if (*alive) done(r);
        }, Qt::QueuedConnection);
      }
    });
  }, Qt::QueuedConnection);
}

}  // namespace emu::frontend
