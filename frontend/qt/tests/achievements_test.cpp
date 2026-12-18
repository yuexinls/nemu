// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// RetroAchievements with a fake server answering as RetroAchievements does
// (the JSON forms of rcheevos' own tests) and the real NES core running
// nestest: sign-in, tokens, identifying the game, an achievement unlocking
// from the game's memory and reported to the server, the list, and the cases
// where achievements stay off.
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>
#include <QUrlQuery>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/tests/test_util.h"
#include "frontend/qt/achievements.h"
#include "frontend/session.h"
#include "nes/core/nes.h"

using namespace emu;
using namespace emu::frontend;

namespace {

struct FakeServer {
  QStringList requests;  // "r" of each
  QString award_for;     // the achievement id of the last unlock reported
  bool unknown_game = false;
  void operator()(const QString& url, const QByteArray& post, const QString&, const Achievements::Done& done) {
    const QUrlQuery q(QString::fromUtf8(post.isEmpty() ? QUrl(url).query().toUtf8() : post));
    const QString r = q.queryItemValue("r");
    requests << r;
    QByteArray body = R"({"Success":true})";
    int status = 200;
    if (r == "login2") {
      if (q.queryItemValue("p") == "right" || q.queryItemValue("t") == "TOKEN123") {
        body = R"({"Success":true,"User":"Tester","DisplayName":"Tester","Token":"TOKEN123","Score":10,"SoftcoreScore":5,"Messages":0,"Permissions":1,"AccountType":"Registered"})";
      } else {
        status = 401;
        body = q.hasQueryItem("t") ? R"({"Success":false,"Status":401,"Code":"expired_token","Error":"The access token has expired."})"
                                   : R"({"Success":false,"Status":401,"Code":"invalid_credentials","Error":"Invalid User/Password combination. Please try again."})";
      }
    } else if (r == "achievementsets") {
      if (unknown_game) {
        body = R"({"Success":true,"GameId":0,"Title":"","ConsoleId":7,"ImageIconUrl":"","RichPresenceGameId":0,"RichPresencePatch":"","Sets":[]})";
      } else {
        body = R"({"Success":true,"GameId":777,"Title":"Test Game","ConsoleId":7,"ImageIconUrl":"http://server/i.png",)"
               R"("RichPresenceGameId":777,"RichPresencePatch":"","Sets":[{"AchievementSetId":1,"GameId":777,"Title":null,"Type":"core",)"
               R"("ImageIconUrl":"http://server/i.png","Achievements":[)"
               R"({"ID":1001,"Title":"Fifty","Description":"RAM 10 is 90","Flags":3,"Points":10,"MemAddr":"0xH0010=90","Author":"A","BadgeName":"00001","Created":1,"Modified":1},)"
               R"({"ID":1002,"Title":"Never","Description":"Impossible","Flags":3,"Points":5,"MemAddr":"0xH0011=1_0xH0011=2","Author":"A","BadgeName":"00002","Created":1,"Modified":1})"
               R"(],"Leaderboards":[]}]})";
      }
    } else if (r == "startsession") {
      body = R"({"Success":true,"Unlocks":[],"HardcoreUnlocks":[],"ServerNow":1700000000})";
    } else if (r == "awardachievement") {
      award_for = q.queryItemValue("a");
      CHECK(q.queryItemValue("h") == "0");  // softcore
      body = R"({"Success":true,"Score":10,"SoftcoreScore":15,"AchievementID":1001,"AchievementsRemaining":1})";
    }
    QMetaObject::invokeMethod(qApp, [done, status, body] { done(status, body); }, Qt::QueuedConnection);
  }
};

template <typename F>
bool wait_for(F f, int ms = 5000) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) {
    if (f()) return true;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
  return f();
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  CHECK(QRegularExpression(R"(^Nukora/\d+\.\d+\.\d+ \(.+\) nes/\d+\.\d+\.\d+$)").match(Achievements::userAgent()).hasMatch());
  if (argc < 2) return test_exit_code("achievements_test");

  FakeServer server;
  Achievements a;
  a.setTransport([&](const QString& u, const QByteArray& p, const QString& t, Achievements::Done d) { server(u, p, t, d); });
  QSignalSpy failed(&a, &Achievements::loginFailed), tokens(&a, &Achievements::tokenChanged), unlocks(&a, &Achievements::unlocked);

  // Sign-in: a wrong password, then the right one; the token is what is kept.
  a.login("Tester", "wrong");
  CHECK(wait_for([&] { return failed.count() == 1; }));
  CHECK(failed.first().first().toString().contains("Invalid"));
  CHECK(!a.loggedIn() && tokens.count() == 0);
  a.login("Tester", "right");
  CHECK(wait_for([&] { return a.loggedIn(); }));
  CHECK(a.userName() == "Tester" && a.loginName() == "Tester" && a.token() == "TOKEN123" && tokens.count() == 1);
  CHECK(!a.busy());

  // A game: the real NES core and a Session calling doFrame after each frame.
  const std::string game = (std::filesystem::temp_directory_path() / "nukora_ach_test.nes").string();
  std::filesystem::copy_file(argv[1], game, std::filesystem::copy_options::overwrite_existing);
  AudioOutput silent;
  nes::Nes con;
  Session session(silent, con, Session::Options{});
  session.each_frame = [&](Console& c) { a.doFrame(c); };
  CHECK(session.load(game));
  a.startGame("nes", QString::fromStdString(game), false);
  // (rc_client reads memory only during frames, and finishes loading in one: keep playing.)
  CHECK(wait_for([&] {
    session.run_step();
    return a.gameActive();
  }));
  CHECK(a.totalCount() == 2 && a.unlockedCount() == 0 && a.gameStatus().isEmpty());
  CHECK(server.requests.contains("achievementsets") && server.requests.contains("startsession"));
  QVariantList list = a.achievementList();
  CHECK(list.size() == 2 && !list[0].toMap().value("unlocked").toBool());
  CHECK(list[0].toMap().value("points").toInt() == 10 || list[1].toMap().value("points").toInt() == 10);

  // Achievements need their condition false before it can come true.
  for (int i = 0; i < 5; ++i) {
    con.bus().write(0x10, 0);
    session.run_step();
    QCoreApplication::processEvents();
  }
  CHECK(server.award_for.isEmpty());
  // The memory moves (a reload builds the console anew behind the same Console
  // object: a recording or replay starting): what the old place holds no longer counts.
  nes::Nes moved;
  {
    std::ifstream f(game, std::ios::binary);
    const std::vector<u8> rom((std::istreambuf_iterator<char>(f)), {});
    std::string err;
    CHECK(moved.load(rom.data(), rom.size(), err));
  }
  moved.bus().write(0x10, 0);
  session.each_frame = [&](Console&) { a.doFrame(moved); };
  for (int i = 0; i < 5; ++i) {
    con.bus().write(0x10, 90);
    session.run_step();
    QCoreApplication::processEvents();
  }
  CHECK(server.award_for.isEmpty() && unlocks.count() == 0);
  for (int i = 0; i < 3; ++i) {
    moved.bus().write(0x10, 90);
    session.run_step();
  }
  CHECK(wait_for([&] { return server.award_for == "1001"; }));  // reported to the server
  CHECK(wait_for([&] { return unlocks.count() == 1; }));  // for the unlock card: title, description, points, badge
  CHECK(unlocks.first().at(0).toString() == "Fifty" && unlocks.first().at(1).toString() == "RAM 10 is 90");
  CHECK(unlocks.first().at(2).toInt() == 10 && unlocks.first().at(3).toString().endsWith("00001.png"));
  CHECK(wait_for([&] { return a.unlockedCount() == 1; }));
  list = a.achievementList();
  CHECK(list[0].toMap().value("title").toString() == "Fifty" && list[0].toMap().value("unlocked").toBool());  // unlocked first

  // Closing the game or starting another: whenever the game reads as active its list is
  // there (the library keeps the list on these signals; an empty one would replace it).
  int active_but_empty = 0;
  auto watch = [&] {
    if (a.gameActive() && a.achievementList().isEmpty()) ++active_but_empty;
  };
  QMetaObject::Connection w1 = QObject::connect(&a, &Achievements::progressChanged, watch);
  QMetaObject::Connection w2 = QObject::connect(&a, &Achievements::gameChanged, watch);
  a.stopGame();
  CHECK(!a.gameActive() && active_but_empty == 0);
  a.startGame("nes", QString::fromStdString(game), false);
  CHECK(wait_for([&] {
    session.run_step();
    return a.gameActive();
  }));
  a.startGame("nes", QString::fromStdString(game), false);  // (another game while one is active)
  CHECK(!a.gameActive());
  CHECK(wait_for([&] {
    session.run_step();
    return a.gameActive();
  }));
  a.stopGame();
  CHECK(active_but_empty == 0);
  QObject::disconnect(w1);
  QObject::disconnect(w2);

  // Mods on, an unsupported console, an unknown game: achievements stay off.
  a.startGame("nes", QString::fromStdString(game), true);
  CHECK(!a.gameActive() && a.gameStatus().contains("mods"));
  a.startGame("test", QString::fromStdString(game), false);
  CHECK(!a.gameActive() && a.gameStatus().contains("console"));
  server.unknown_game = true;
  a.startGame("nes", QString::fromStdString(game), false);
  CHECK(wait_for([&] {
    session.run_step();
    return !a.gameStatus().startsWith("Looking");
  }));
  CHECK(!a.gameActive() && a.gameStatus().contains("does not know this game"));
  a.stopGame();
  CHECK(a.gameStatus().isEmpty() && a.totalCount() == 0);

  // Signing out forgets the token; an expired token at start-up is dropped too.
  a.logout();
  CHECK(!a.loggedIn() && a.token().isEmpty() && tokens.count() == 2);
  a.loginWithToken("Tester", "OLD");
  CHECK(wait_for([&] { return failed.count() == 2; }));
  CHECK(tokens.count() == 3 && !a.loggedIn());
  a.loginWithToken("Tester", "TOKEN123");
  CHECK(wait_for([&] { return a.loggedIn(); }));
  std::filesystem::remove(game);
  return test_exit_code("achievements_test");
}
