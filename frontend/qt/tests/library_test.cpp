// Copyright (c) 2026 Nemu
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

  {  // A scan running when the library goes away is cancelled cleanly.
    Library lib(registry, data);
    CHECK(lib.open());
    lib.rescan();
  }
  return test_exit_code("library_test");
}
