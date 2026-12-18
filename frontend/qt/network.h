// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QByteArray>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QString>
#include <QThread>
#include <atomic>
#include <functional>
#include <memory>

namespace emu::frontend {

// HTTP off the interface thread. QNetworkAccessManager does some of its work
// on the thread that starts a request - on Windows, finding the system proxy
// and setting up TLS the first time, which can take seconds - so requests
// started from the interface froze it (a RetroAchievements unlock, then the
// badge download a moment later: two freezes). Here every request is started
// on a thread of its own and the answer comes back, as an event, on the thread
// of the object that asked; nothing is delivered once that object is gone.
class Network {
 public:
  struct Result {
    int status = 0;  // HTTP status, 0 with no answer (offline, timeout)
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    QString error_string;
    QByteArray data;
  };
  using Done = std::function<void(const Result&)>;

  Network();
  ~Network();  // (aborts what is still in flight; its callbacks never run)
  Network(const Network&) = delete;
  Network& operator=(const Network&) = delete;

  // An empty `post` is a GET. `done` runs on `context`'s thread.
  void send(const QNetworkRequest& request, const QByteArray& post, QObject* context, Done done);
  void get(const QNetworkRequest& request, QObject* context, Done done) { send(request, {}, context, std::move(done)); }

 private:
  std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
  QThread thread_;
  QObject* worker_;  // lives on thread_ (and owns the access manager)
};

}  // namespace emu::frontend
