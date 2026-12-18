// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The game library without a window: scanning folders, hashing past the dump
// header, renames and copies, missing files and folders, favorites, hidden
// games, play time, snapshots, the list model's search/sort/filter and texts.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "common/tests/test_util.h"
#include "frontend/cores.h"
#include "frontend/qt/game_list_model.h"
#include "frontend/qt/library.h"
#include "frontend/qt/metadata.h"
#include <QImage>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUrl>

using namespace emu::frontend;
using emu::CoreRegistry;

namespace {

QByteArray nes_rom(char fill, char header_byte7 = 0) {
  QByteArray rom("NES\x1a", 4);
  rom += char(1);  // 16 KB PRG
  rom += char(0);  // CHR RAM
  rom += char(0);
  rom += header_byte7;
  rom += QByteArray(8, 0);
  QByteArray prg(16384, fill);
  prg[0x3FFC] = 0x00;  // reset vector 000
  prg[0x3FFD] = char(0x80);
  return rom + prg;
}

bool write(const QString& path, const QByteArray& data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QString sha1_after_header(const QByteArray& rom) {
  return QString::fromLatin1(QCryptographicHash::hash(rom.mid(16), QCryptographicHash::Sha1).toHex());
}

int find(const GameListModel& m, const QString& title) {
  for (int i = 0; i < m.rowCount(); ++i)
    if (m.data(m.index(i), GameListModel::TitleRole).toString() == title) return i;
  return -1;
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  CoreRegistry registry;
  register_cores(registry);
  QTemporaryDir tmp;
  const QString data = tmp.filePath("data"), games = tmp.filePath("Jeux vidéo");

  // Texts.
  CHECK(GameListModel::playedText(0) == "Not played yet");
  CHECK(GameListModel::playedText(59) == "Under a minute");
  CHECK(GameListModel::playedText(45 * 60 + 30) == "45 min");
  CHECK(GameListModel::playedText(3 * 3600 + 12 * 60) == "3 h 12 min");
  CHECK(GameListModel::playedText(2 * 3600) == "2 h");
  CHECK(GameListModel::playedText(12 * 3600 + 5 * 60) == "12 h");
  const qint64 now = QDateTime(QDate(2026, 12, 15), QTime(20, 0)).toSecsSinceEpoch();
  CHECK(GameListModel::lastPlayedText(0, now) == "Never");
  CHECK(GameListModel::lastPlayedText(now - 3600, now) == "Today");
  CHECK(GameListModel::lastPlayedText(now - 24 * 3600, now) == "Yesterday");
  CHECK(GameListModel::lastPlayedText(now - 3 * 24 * 3600, now) == "3 days ago");
  CHECK(GameListModel::lastPlayedText(QDateTime(QDate(2026, 11, 2), QTime(12, 0)).toSecsSinceEpoch(), now) == "2 Nov 2026");

  // The same game dumped with two different headers is one game (header skipped).
  const QByteArray zelda = nes_rom('Z'), zelda_other_header = nes_rom('Z', 0x10), mario = nes_rom('M');
  CHECK(write(games + "/Legend of Zelda, The (USA) (Rev 1).nes", zelda));
  CHECK(write(games + "/sub/Super Mario Bros. (World).nes", mario));
  CHECK(write(games + "/sub/Zelda copy.nes", zelda_other_header));
  CHECK(write(games + "/notes.txt", "not a game"));
  CHECK(write(games + "/fake.nes", "not a NES file"));  // listed: the NES core claims .nes files by name
  Library::Identity id;
  CHECK(Library::identify(registry, games + "/sub/Zelda copy.nes", &id));
  CHECK(id.system == "nes" && id.hash == sha1_after_header(zelda));

  {
    Library lib(registry, data);
    CHECK(lib.open());
    CHECK(QFile::exists(data + "/library.sqlite3"));
    GameListModel model(&lib);
    CHECK(model.total() == 0);
    lib.addFolder(games);
    CHECK(lib.scanning());
    lib.waitForScan();
    CHECK(!lib.scanning());
    CHECK(lib.folders() == QStringList{QDir::cleanPath(games)});
    // Zelda (2 files, 1 game), Mario, and fake.nes (the NES core takes .nes by name: it is listed,
    // and fails at load with a proper message).
    CHECK_EQ(model.total(), 3);
    const int z = find(model, "The Legend of Zelda");
    CHECK(z >= 0);
    CHECK(model.data(model.index(z), GameListModel::TagsRole).toStringList() == (QStringList{"USA", "Rev 1"}));
    CHECK(model.data(model.index(z), GameListModel::SystemNameRole).toString() == "Nintendo Entertainment System");
    CHECK(model.data(model.index(z), GameListModel::HashRole).toString() == sha1_after_header(zelda));
    CHECK(model.data(model.index(z), GameListModel::PlayedTextRole).toString() == "Not played yet");
    CHECK(model.data(model.index(z), GameListModel::SnapshotRole).toString().isEmpty());

    // Sorted by name, case-insensitively; favorites first in any order.
    CHECK(model.data(model.index(0), GameListModel::TitleRole).toString() == "fake");
    CHECK(model.data(model.index(1), GameListModel::TitleRole).toString() == "Super Mario Bros.");
    const QString mario_hash = sha1_after_header(mario), zelda_hash = sha1_after_header(zelda);
    lib.setFavorite(zelda_hash, true);
    CHECK(model.data(model.index(0), GameListModel::TitleRole).toString() == "The Legend of Zelda");
    model.setFavoritesOnly(true);
    CHECK_EQ(model.count(), 1);
    model.setFavoritesOnly(false);

    // Play time and last played: sessions add up; sorting by them.
    const qint64 s1 = lib.beginSession(mario_hash);
    lib.updateSession(s1, 600);
    const qint64 s2 = lib.beginSession(mario_hash);
    lib.updateSession(s2, 125);
    const int m = find(model, "Super Mario Bros.");
    CHECK(model.data(model.index(m), GameListModel::SecondsRole).toLongLong() == 725);
    CHECK(model.data(model.index(m), GameListModel::PlayedTextRole).toString() == "12 min");
    CHECK(model.data(model.index(m), GameListModel::LastPlayedTextRole).toString() == "Today");
    {  // play time ticking while a game runs: rows update in place, the view is not rebuilt
      int resets = 0, changes = 0;
      auto c1 = QObject::connect(&model, &QAbstractItemModel::modelReset, [&] { ++resets; });
      auto c2 = QObject::connect(&model, &QAbstractItemModel::dataChanged, [&] { ++changes; });
      lib.updateSession(s2, 185);
      CHECK_EQ(resets, 0);
      CHECK(changes > 0);
      CHECK(model.data(model.index(m), GameListModel::SecondsRole).toLongLong() == 785);
      QObject::disconnect(c1);
      QObject::disconnect(c2);
      lib.updateSession(s2, 125);  // (back, for what follows)
    }
    model.setSortKey(GameListModel::ByTimePlayed);
    CHECK(model.data(model.index(0), GameListModel::TitleRole).toString() == "The Legend of Zelda");  // favorite
    CHECK(model.data(model.index(1), GameListModel::TitleRole).toString() == "Super Mario Bros.");
    lib.setFavorite(zelda_hash, false);
    model.setSortKey(GameListModel::ByLastPlayed);
    CHECK(model.data(model.index(0), GameListModel::TitleRole).toString() == "Super Mario Bros.");
    model.setSortKey(GameListModel::ByName);

    // Search: title, tags, system.
    model.setSearch("zel");
    CHECK_EQ(model.count(), 1);
    model.setSearch("rev 1");
    CHECK_EQ(model.count(), 1);
    model.setSearch("nintendo");
    CHECK_EQ(model.count(), 3);
    model.setSearch("");

    // Hidden: gone from the list unless asked for.
    lib.setHidden(sha1_after_header("not a NES file"), true);  // (no header to skip)
    CHECK_EQ(model.count(), 3);  // the fake file's hash covers all of it: not that one
    const int f = find(model, "fake");
    lib.setHidden(model.data(model.index(f), GameListModel::HashRole).toString(), true);
    CHECK_EQ(model.count(), 2);
    CHECK_EQ(model.hiddenCount(), 1);
    model.setShowHidden(true);
    CHECK_EQ(model.count(), 3);
    CHECK(model.get(find(model, "fake")).value("hidden").toBool());
    model.setShowHidden(false);

    // Snapshots: a new one is a new URL.
    CHECK(lib.snapshotPath(mario_hash) == QDir(data).filePath("snapshots/" + mario_hash + ".png"));
    lib.noteSnapshot(mario_hash);
    const QString url1 = model.data(model.index(find(model, "Super Mario Bros.")), GameListModel::SnapshotRole).toString();
    CHECK(url1.contains(mario_hash) && url1.contains("?v="));
    QTest::qWait(5);
    lib.noteSnapshot(mario_hash);
    CHECK(model.data(model.index(find(model, "Super Mario Bros.")), GameListModel::SnapshotRole).toString() != url1);
  }

  {  // Everything survives a restart; renames keep play time; deletions drop out.
    Library lib(registry, data);
    CHECK(lib.open());
    GameListModel model(&lib);
    CHECK_EQ(model.total(), 3);
    CHECK(QFile::rename(games + "/sub/Super Mario Bros. (World).nes", games + "/Mario (Europe).nes"));
    CHECK(QFile::remove(games + "/fake.nes"));
    CHECK(QFile::remove(games + "/Legend of Zelda, The (USA) (Rev 1).nes"));  // the copy remains
    lib.rescan();
    lib.waitForScan();
    CHECK_EQ(model.total(), 2);
    const int m = find(model, "Mario");
    CHECK(m >= 0 && model.data(model.index(m), GameListModel::SecondsRole).toLongLong() == 725);
    CHECK(model.data(model.index(m), GameListModel::TagsRole).toStringList() == QStringList{"Europe"});
    CHECK(find(model, "Zelda copy") >= 0);  // the game lives on through its other file

    // A game opened from elsewhere joins the list, and is recognized by hash.
    const QString loose = tmp.filePath("Desktop/Some Zelda.nes");
    CHECK(write(loose, zelda));
    CHECK(lib.recordFile(loose) == sha1_after_header(zelda));
    CHECK_EQ(model.total(), 2);           // same game as "Zelda copy"
    CHECK(lib.recordFile(tmp.filePath("Desktop/nothing.nes")).isEmpty());  // missing file
    CHECK(write(tmp.filePath("Desktop/readme.txt"), "x"));
    CHECK(lib.recordFile(tmp.filePath("Desktop/readme.txt")).isEmpty());   // no core runs it

    // An offline folder keeps its games; a removed folder drops them.
    CHECK(QDir(games).rename(games, games + " (offline)"));
    lib.rescan();
    lib.waitForScan();
    CHECK_EQ(model.total(), 2);
    CHECK(QDir().rename(games + " (offline)", games));
    lib.removeFolder(games);
    CHECK_EQ(model.total(), 1);  // only the loose file remains
    CHECK(model.data(model.index(0), GameListModel::PathRole).toString().endsWith("Some Zelda.nes"));
    CHECK(QFile::remove(loose));
    lib.rescan();
    lib.waitForScan();
    CHECK_EQ(model.total(), 0);
    // Adding the folder back: the play time was kept (it belongs to the game, not the file).
    lib.addFolder(games);
    lib.waitForScan();
    CHECK(model.data(model.index(find(model, "Mario")), GameListModel::SecondsRole).toLongLong() == 725);
  }

  {  // Names and box art from libretro (servers replaced by local folders).
    CHECK(Metadata::thumbnailName("Tom & Jerry: A/B? <x> \"y\" `z` *|\\") == "Tom _ Jerry_ A_B_ _x_ _y_ _z_ ___");
    {  // a file the database does not know by contents: the closest name by title and region
      const QStringList names = {"Star Fox (Japan)", "Star Fox (USA)", "Star Fox (USA) (Rev 2)", "Starwing (Europe)",
                                 "Star Fox 2 (Japan)", "Star Fox (USA) (Beta)"};
      CHECK(Metadata::guessName(names, "Star Fox (U) (V1.2) [!]") == "Star Fox (USA)");
      CHECK(Metadata::guessName(names, "Star Fox (J)") == "Star Fox (Japan)");
      CHECK(Metadata::guessName(names, "star fox") == "Star Fox (USA)");
      CHECK(Metadata::guessName(names, "Starwing (E) [!]") == "Starwing (Europe)");
      CHECK(Metadata::guessName(names, "Star Fox 2") == "Star Fox 2 (Japan)");
      CHECK(Metadata::guessName(names, "Stunt Race FX (U)").isEmpty());
    }
    CHECK(Metadata::libretroSystem("nes") == "Nintendo - Nintendo Entertainment System");
    CHECK(Metadata::libretroSystem("test").isEmpty());
    const QByteArray zelda2 = nes_rom('L'), mario2 = nes_rom('S'), tom = nes_rom('T'), none = nes_rom('N'), rev = nes_rom('R');
    const QString sys = "Nintendo - Nintendo Entertainment System";
    const QString server = tmp.filePath("server");
    QByteArray dat = "clrmamepro (\n\tname \"" + sys.toUtf8() + "\"\n)\n\n";
    auto entry = [&](const QString& name, const QByteArray& rom) {
      dat += "game (\n\tname \"" + name.toUtf8() + "\"\n\trom ( name \"" + name.toUtf8() + ".unh\" size 16384 crc 00000000 md5 0 sha1 " +
             sha1_after_header(rom).toUpper().toLatin1() + " )\n)\n";
    };
    entry("Legend of Zelda, The (USA)", zelda2);
    entry("Tom & Jerry (USA)", tom);
    entry("Nothing Anywhere (Japan)", none);
    entry("Revised Game (USA) (Rev 2)", rev);
    CHECK(write(server + "/db/" + sys + ".dat", dat));
    const auto parsed = Metadata::parseDat(dat);
    CHECK(parsed.size() == 4 && parsed.value(sha1_after_header(zelda2)) == "Legend of Zelda, The (USA)");
    QImage art(36, 51, QImage::Format_RGB32);
    art.fill(Qt::red);
    QDir().mkpath(server + "/thumbs/" + sys + "/Named_Boxarts");
    QDir().mkpath(server + "/gh/Nintendo_-_Nintendo_Entertainment_System/master/Named_Boxarts");
    CHECK(art.save(server + "/thumbs/" + sys + "/Named_Boxarts/Legend of Zelda, The (USA).png"));
    CHECK(art.save(server + "/thumbs/" + sys + "/Named_Boxarts/Tom _ Jerry (USA).png"));
    CHECK(art.save(server + "/gh/Nintendo_-_Nintendo_Entertainment_System/master/Named_Boxarts/Mario Bros (World).png"));
    CHECK(write(server + "/thumbs/" + sys + "/Named_Boxarts/Broken.png", "not a png"));
    // A revision as libretro's repository has it: a git symbolic link, served as its text.
    CHECK(write(server + "/gh/Nintendo_-_Nintendo_Entertainment_System/master/Named_Boxarts/Revised Game (USA) (Rev 2).png",
                "Revised Game (USA).png"));
    CHECK(art.save(server + "/gh/Nintendo_-_Nintendo_Entertainment_System/master/Named_Boxarts/Revised Game (USA).png"));
    Metadata::Sources sources;
    sources.database = QUrl::fromLocalFile(server + "/db").toString() + "/";
    sources.thumbnails = QUrl::fromLocalFile(server + "/thumbs").toString() + "/";
    sources.thumbnails_fallback = QUrl::fromLocalFile(server + "/gh").toString() + "/";

    const QString data2 = tmp.filePath("data2"), dir2 = tmp.filePath("games2");
    CHECK(write(dir2 + "/zelda.nes", zelda2));                // named by the database
    CHECK(write(dir2 + "/Mario Bros (World).nes", mario2));   // unknown to it: by file name, on the fallback
    CHECK(write(dir2 + "/tom.nes", tom));                     // '&' in its name
    CHECK(write(dir2 + "/x.nes", none));                      // no art anywhere
    CHECK(write(dir2 + "/Broken.nes", nes_rom('B')));         // "art" that is not a picture
    CHECK(write(dir2 + "/rev.nes", rev));                     // its art behind a symbolic link
    {
      Library lib(registry, data2);
      CHECK(lib.open());
      GameListModel model(&lib);
      Metadata meta(&lib, data2, sources);
      lib.addFolder(dir2);
      lib.waitForScan();
      CHECK(meta.waitIdle());
      CHECK(QFile::exists(data2 + "/databases/" + sys + ".dat"));  // cached
      const int z = find(model, "The Legend of Zelda");
      CHECK(z >= 0);
      CHECK(model.data(model.index(z), GameListModel::DbNameRole).toString() == "Legend of Zelda, The (USA)");
      CHECK(model.data(model.index(z), GameListModel::TagsRole).toStringList() == QStringList{"USA"});
      CHECK(model.data(model.index(z), GameListModel::BoxartRole).toString().contains(sha1_after_header(zelda2)));
      CHECK(QImage(lib.boxartPath(sha1_after_header(zelda2))).size() == QSize(36, 51));
      CHECK(find(model, "Tom & Jerry") >= 0 && QFile::exists(lib.boxartPath(sha1_after_header(tom))));
      const int m = find(model, "Mario Bros");
      CHECK(m >= 0 && model.data(model.index(m), GameListModel::DbNameRole).toString().isEmpty());
      CHECK(QFile::exists(lib.boxartPath(sha1_after_header(mario2))));  // from the fallback
      CHECK(QImage(lib.boxartPath(sha1_after_header(rev))).size() == QSize(36, 51));  // the link followed
      LibraryGame g;
      CHECK(lib.game(sha1_after_header(none), &g) && g.boxart_state == 2 && g.boxart.isEmpty());  // none: noted
      CHECK(find(model, "Nothing Anywhere") >= 0);
      CHECK(lib.game(sha1_after_header(nes_rom('B')), &g) && g.boxart_state == 2);  // not a picture: none
      CHECK(!QFile::exists(lib.boxartPath(sha1_after_header(nes_rom('B')))));
      // Nothing is asked for again at once.
      CHECK(QFile::remove(server + "/thumbs/" + sys + "/Named_Boxarts/Legend of Zelda, The (USA).png"));
      meta.refresh();
      CHECK(meta.waitIdle());
      CHECK(QFile::exists(lib.boxartPath(sha1_after_header(zelda2))));
    }
    {  // A new start: the database comes from the cache (the server is gone); turned off: nothing.
      CHECK(QDir(server + "/db").removeRecursively());
      CHECK(write(dir2 + "/More (USA).nes", nes_rom('O')));
      CHECK(art.save(server + "/thumbs/" + sys + "/Named_Boxarts/More (USA).png"));
      Library lib(registry, data2);
      CHECK(lib.open());
      GameListModel model(&lib);
      Metadata meta(&lib, data2, sources);
      meta.setEnabled(false);
      lib.rescan();
      lib.waitForScan();
      CHECK(meta.waitIdle());
      CHECK(!QFile::exists(lib.boxartPath(sha1_after_header(nes_rom('O')))));
      meta.setEnabled(true);
      CHECK(meta.waitIdle());
      CHECK(QFile::exists(lib.boxartPath(sha1_after_header(nes_rom('O')))));
      CHECK(find(model, "The Legend of Zelda") >= 0);  // the name survived (it is stored)
    }
  }

  {  // A library made by M12 (schema 1) opens and keeps its games and play time.
    const QString data3 = tmp.filePath("data3");
    QDir().mkpath(data3);
    {
      QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "v1");
      db.setDatabaseName(data3 + "/library.sqlite3");
      CHECK(db.open());
      QSqlQuery q(db);
      for (const char* sql :
           {"CREATE TABLE folders (path TEXT PRIMARY KEY)",
            "CREATE TABLE files (path TEXT PRIMARY KEY, folder TEXT NOT NULL, size INTEGER, mtime INTEGER, hash TEXT NOT NULL, crc32 INTEGER, system TEXT NOT NULL)",
            "CREATE TABLE games (hash TEXT PRIMARY KEY, system TEXT NOT NULL, added INTEGER, favorite INTEGER DEFAULT 0, hidden INTEGER DEFAULT 0, snapshot_time INTEGER DEFAULT 0)",
            "CREATE TABLE sessions (id INTEGER PRIMARY KEY AUTOINCREMENT, hash TEXT NOT NULL, started INTEGER NOT NULL, seconds INTEGER NOT NULL DEFAULT 0)",
            "INSERT INTO files VALUES('/x/Old Game (USA).nes', '', 1, 1, 'abc', 0, 'nes')",
            "INSERT INTO games VALUES('abc', 'nes', 1, 1, 0, 0)",
            "INSERT INTO sessions(hash, started, seconds) VALUES('abc', 100, 3600)",
            "PRAGMA user_version = 1"})
        CHECK(q.exec(sql));
      db.close();
    }
    QSqlDatabase::removeDatabase("v1");
    Library lib(registry, data3);
    CHECK(lib.open());
    LibraryGame g;
    CHECK(lib.game("abc", &g) && g.seconds == 3600 && g.favorite && g.title == "Old Game" && g.boxart_state == 0);
    CHECK(lib.addCheat("abc", "SXIOPO", "lives") > 0 && lib.cheats("abc").size() == 1);
  }

  {  // Achievements as last seen: counts and the newest badges in the list; the full list kept.
    const QString data4 = tmp.filePath("data4"), dir4 = tmp.filePath("games4");
    CHECK(write(dir4 + "/Game (USA).nes", nes_rom('G')));
    Library lib(registry, data4);
    CHECK(lib.open());
    GameListModel model(&lib);
    lib.addFolder(dir4);
    lib.waitForScan();
    const QString hash = sha1_after_header(nes_rom('G'));
    QVariantList list;
    for (int i = 1; i <= 8; ++i)
      list << QVariantMap{{"id", 100 + i}, {"title", "Ach " + QString::number(i)}, {"description", "d"}, {"points", 5},
                          {"unlocked", i <= 7}, {"unlockTime", i <= 7 ? 1000 + i : 0},
                          {"badgeUnlocked", "http://b/" + QString::number(i) + ".png"},
                          {"badgeLocked", "http://b/" + QString::number(i) + "_lock.png"}};
    lib.storeAchievements(hash, list);
    CHECK(model.data(model.index(0), GameListModel::AchTotalRole).toInt() == 8);
    CHECK(model.data(model.index(0), GameListModel::AchUnlockedRole).toInt() == 7);
    const QStringList badges = model.data(model.index(0), GameListModel::AchBadgesRole).toStringList();
    CHECK(badges.size() == Library::kBadgePreview && badges.first() == "http://b/7.png");  // newest first
    const QVariantList stored = lib.storedAchievements(hash);
    CHECK(stored.size() == 8 && stored.first().toMap().value("title") == "Ach 7");
    CHECK(stored.last().toMap().value("badge") == "http://b/8_lock.png" && !stored.last().toMap().value("unlocked").toBool());
    lib.storeAchievements(hash, list.mid(0, 2));  // replaced, not added to
    CHECK(lib.storedAchievements(hash).size() == 2);

    // Badges become files in the data folder (from a "server" folder here), and the
    // library then points at those files: shown offline, never fetched twice.
    const QString server = tmp.filePath("badge_server");
    QDir().mkpath(server);
    QVariantList withBadges;
    for (int i = 1; i <= 3; ++i) {
      QImage b(16, 16, QImage::Format_RGB32);
      b.fill(QColor(40 * i, 80, 120));
      CHECK(b.save(server + "/" + QString::number(500 + i) + ".png"));
      CHECK(b.save(server + "/" + QString::number(500 + i) + "_lock.png"));
      withBadges << QVariantMap{{"id", i}, {"title", "B" + QString::number(i)}, {"points", 1}, {"unlocked", i <= 2},
                                {"unlockTime", 10 + i},
                                {"badgeUnlocked", QUrl::fromLocalFile(server + "/" + QString::number(500 + i) + ".png").toString()},
                                {"badgeLocked", QUrl::fromLocalFile(server + "/" + QString::number(500 + i) + "_lock.png").toString()}};
    }
    Metadata meta(&lib, data4, Metadata::Sources{});
    meta.setEnabled(false);  // (badges come regardless: they belong to achievements, not box art)
    lib.storeAchievements(hash, withBadges);
    CHECK(meta.waitIdle());
    CHECK(QFile::exists(data4 + "/badges/502.png") && QFile::exists(data4 + "/badges/503_lock.png"));
    CHECK(model.data(model.index(0), GameListModel::AchBadgesRole).toStringList().value(0) ==
          QUrl::fromLocalFile(data4 + "/badges/502.png").toString());
    CHECK(lib.localBadge("https://media.example/Badge/502.png") == QUrl::fromLocalFile(data4 + "/badges/502.png").toString());
    CHECK(lib.localBadge("https://media.example/Badge/999.png") == "https://media.example/Badge/999.png");  // not saved: the URL
    CHECK(lib.storedAchievements(hash).last().toMap().value("badge").toString().endsWith("/badges/503_lock.png"));
  }

  {  // A scan running when the library goes away is cancelled cleanly.
    Library lib(registry, data);
    CHECK(lib.open());
    lib.rescan();
  }
  return test_exit_code("library_test");
}
