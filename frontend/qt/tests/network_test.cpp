// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Network: requests start on its own thread (never the caller's), answers come
// back on the caller's thread, and an object deleted meanwhile gets nothing.
// A small HTTP server on localhost answers, slowly when asked to.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimer>
#include <atomic>
#include <memory>

#include "common/tests/test_util.h"
#include "frontend/qt/network.h"

using emu::frontend::Network;

namespace {

// Answers "GET /x" with "x" (POST: the body echoed); "/slow" waits 300 ms.
class Server : public QTcpServer {
 public:
  Server() { listen(QHostAddress::LocalHost); }
  QString url(const QString& path) const { return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path); }

 protected:
  void incomingConnection(qintptr fd) override {
    auto* s = new QTcpSocket(this);
    s->setSocketDescriptor(fd);
    auto buf = std::make_shared<QByteArray>();
    connect(s, &QTcpSocket::readyRead, s, [s, buf] {
      *buf += s->readAll();
      const int end = buf->indexOf("\r\n\r\n");
      if (end < 0) return;
      const QList<QByteArray> line = buf->left(buf->indexOf("\r\n")).split(' ');
      int length = 0;
      for (const QByteArray& h : buf->left(end).split('\n')) {
        if (h.toLower().startsWith("content-length:")) length = h.mid(15).trimmed().toInt();
      }
      if (buf->size() < end + 4 + length) return;
      const QByteArray path = line.value(1);
      const QByteArray body = line.value(0) == "POST" ? buf->mid(end + 4, length) : path.mid(1);
      buf->clear();
      auto answer = [s, body, path] {
        const QByteArray status = path == "/missing" ? "404 Not Found" : "200 OK";
        s->write("HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) +
                 "\r\nConnection: close\r\n\r\n" + body);
        s->disconnectFromHost();
      };
      if (path == "/slow") QTimer::singleShot(300, s, answer); else answer();
    });
  }
};

bool wait_for(const std::function<bool()>& done, int ms = 5000) {
  QElapsedTimer t;
  t.start();
  while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  return done();
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  Server server;
  CHECK(server.isListening());
  QThread* const main_thread = QThread::currentThread();

  {  // GET and POST, answered on this thread
    Network net;
    QObject ctx;
    Network::Result got, posted;
    QThread* got_on = nullptr;
    bool got_done = false, post_done = false;
    net.get(QNetworkRequest(QUrl(server.url("/hello"))), &ctx, [&](const Network::Result& r) {
      got = r;
      got_on = QThread::currentThread();
      got_done = true;
    });
    QNetworkRequest req(QUrl(server.url("/post")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "text/plain");
    net.send(req, "body text", &ctx, [&](const Network::Result& r) { posted = r; post_done = true; });
    CHECK(wait_for([&] { return got_done && post_done; }));
    CHECK_EQ(got.status, 200);
    CHECK(got.error == QNetworkReply::NoError);
    CHECK(got.data == "hello");
    CHECK(got_on == main_thread);
    CHECK_EQ(posted.status, 200);
    CHECK(posted.data == "body text");
  }

  {  // errors: an HTTP error status, and no server at all (status 0)
    Network net;
    QObject ctx;
    Network::Result missing, refused;
    bool a = false, b = false;
    net.get(QNetworkRequest(QUrl(server.url("/missing"))), &ctx, [&](const Network::Result& r) { missing = r; a = true; });
    net.get(QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:1/"))), &ctx,
            [&](const Network::Result& r) { refused = r; b = true; });
    CHECK(wait_for([&] { return a && b; }));
    CHECK_EQ(missing.status, 404);
    CHECK(missing.error == QNetworkReply::ContentNotFoundError);
    CHECK_EQ(refused.status, 0);
    CHECK(refused.error != QNetworkReply::NoError);
  }

  {  // send() returns at once even while earlier requests are still slow
    Network net;
    QObject ctx;
    int done = 0;
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < 4; ++i) net.get(QNetworkRequest(QUrl(server.url("/slow"))), &ctx, [&](const Network::Result&) { ++done; });
    CHECK(t.elapsed() < 50);
    CHECK_EQ(done, 0);
    CHECK(wait_for([&] { return done == 4; }));
  }

  {  // the asking object is deleted first: its callback never runs
    Network net;
    bool ran = false;
    auto ctx = std::make_unique<QObject>();
    net.get(QNetworkRequest(QUrl(server.url("/slow"))), ctx.get(), [&](const Network::Result&) { ran = true; });
    ctx.reset();
    QTest::qWait(600);
    CHECK(!ran);
  }

  {  // Network deleted with a request in flight: no callback, no hang
    bool ran = false;
    QObject ctx;
    QElapsedTimer t;
    t.start();
    {
      Network net;
      net.get(QNetworkRequest(QUrl(server.url("/slow"))), &ctx, [&](const Network::Result&) { ran = true; });
      QTest::qWait(50);
    }
    QTest::qWait(500);
    CHECK(!ran);
    CHECK(t.elapsed() < 2000);
  }

  return test_exit_code("network_test");
}
