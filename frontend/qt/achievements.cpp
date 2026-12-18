// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/qt/achievements.h"

#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSysInfo>
#include <QUrl>
#include <algorithm>
#include <cstring>

#include "rc_client.h"
#include "rc_consoles.h"

namespace emu::frontend {

namespace {

Achievements* self_of(rc_client_t* client) { return static_cast<Achievements*>(rc_client_get_userdata(client)); }

int console_id(const QString& system) {
  if (system == "nes") return RC_CONSOLE_NINTENDO;
  if (system == "snes") return RC_CONSOLE_SUPER_NINTENDO;
  return 0;  // no achievements for this console (yet)
}

}  // namespace

// rcheevos calls these (C callbacks) with the client's userdata: the Achievements.
struct AchievementsGlue {
  static uint32_t RC_CCONV readMemory(uint32_t address, uint8_t* buffer, uint32_t num_bytes, rc_client_t* client) {
    Achievements* a = self_of(client);
    for (uint32_t i = 0; i < num_bytes; ++i) {
      uint32_t addr = address + i;
      if (a->nes_mirrors_ && addr < 0x2000) addr &= 0x7FF;  // the NES's RAM repeats up to $1FFF
      uint8_t v = 0;  // unmapped: reads as 0
      for (const Achievements::Region& r : a->regions_)
        if (addr >= r.address && addr - r.address < r.size) {
          v = r.data[addr - r.address];
          break;
        }
      buffer[i] = v;
    }
    return num_bytes;
  }

  static void RC_CCONV serverCall(const rc_api_request_t* request, rc_client_server_callback_t callback,
                                  void* callback_data, rc_client_t* client) {
    Achievements* a = self_of(client);
    const QString url = QString::fromUtf8(request->url);
    const QByteArray post = request->post_data ? QByteArray(request->post_data) : QByteArray();
    const QString type = request->content_type ? QString::fromUtf8(request->content_type) : QString();
    // (Unlocks are requested from the emulation thread: the network lives on the GUI thread.)
    QMetaObject::invokeMethod(
        a,
        [a, url, post, type, callback, callback_data] {
          a->send(url, post, type, [callback, callback_data](int status, const QByteArray& body) {
            rc_api_server_response_t response{};
            response.body = body.constData();
            response.body_length = static_cast<size_t>(body.size());
            response.http_status_code = status;
            callback(&response, callback_data);
          });
        },
        Qt::QueuedConnection);
  }

  static void RC_CCONV eventHandler(const rc_client_event_t* event, rc_client_t* client) {
    Achievements* a = self_of(client);
    QString text;
    bool progress = false;
    switch (event->type) {
      case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
        const QString title = QString::fromUtf8(event->achievement->title);
        const QString description = QString::fromUtf8(event->achievement->description);
        const int points = static_cast<int>(event->achievement->points);
        const QString badge = event->achievement->badge_url ? QString::fromUtf8(event->achievement->badge_url) : QString();
        QMetaObject::invokeMethod(
            a,
            [a, title, description, points, badge] {
              a->updateProgress();
              emit a->unlocked(title, description, points, badge);
            },
            Qt::QueuedConnection);
        return;
      }
      case RC_CLIENT_EVENT_GAME_COMPLETED:
        text = "Every achievement of this game is yours!";
        progress = true;
        break;
      case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
        text = "Leaderboard attempt: " + QString::fromUtf8(event->leaderboard->title);
        break;
      case RC_CLIENT_EVENT_LEADERBOARD_FAILED:
        text = "Leaderboard attempt failed: " + QString::fromUtf8(event->leaderboard->title);
        break;
      case RC_CLIENT_EVENT_SERVER_ERROR:
        text = "RetroAchievements: " + QString::fromUtf8(event->server_error->error_message);
        break;
      case RC_CLIENT_EVENT_DISCONNECTED:
        text = "RetroAchievements cannot be reached; unlocks will be sent later";
        break;
      case RC_CLIENT_EVENT_RECONNECTED:
        text = "RetroAchievements reached again; unlocks sent";
        break;
      case RC_CLIENT_EVENT_RESET:  // (only when hardcore is switched on, which Nukora never does)
      default:
        return;
    }
    QMetaObject::invokeMethod(
        a,
        [a, text, progress] {
          if (progress) a->updateProgress();
          if (!text.isEmpty()) emit a->message(text);
        },
        Qt::QueuedConnection);
  }

  static void RC_CCONV logMessage(const char* message, const rc_client_t*) { qInfo("rcheevos: %s", message); }
};

Achievements::Achievements(QObject* parent) : QObject(parent) {
  client_ = rc_client_create(&AchievementsGlue::readMemory, &AchievementsGlue::serverCall);
  rc_client_set_userdata(client_, this);
  rc_client_set_event_handler(client_, &AchievementsGlue::eventHandler);
  rc_client_set_hardcore_enabled(client_, 0);
  rc_client_set_allow_background_memory_reads(client_, 0);  // memory only from doFrame (the emulation thread)
  rc_client_enable_logging(client_, RC_CLIENT_LOG_LEVEL_INFO, &AchievementsGlue::logMessage);  // (to nukora.log)
}

Achievements::~Achievements() {
  frames_on_ = false;
  rc_client_destroy(client_);
}

void Achievements::setHost(const QString& host) { rc_client_set_host(client_, host.toUtf8().constData()); }

QString Achievements::userAgent() {
  // RetroAchievements' form: Name/version (OS version) core/version, then rcheevos' own clause.
  return QString("Nukora/%1 (%2 %3) nes/%1").arg(kVersion, QSysInfo::productType(), QSysInfo::productVersion());
}

void Achievements::send(const QString& url, const QByteArray& post, const QString& content_type, Done done) {
  if (transport_) {
    transport_(url, post, content_type, std::move(done));
    return;
  }
  QNetworkRequest request{QUrl(url)};
  char clause[64] = {};
  rc_client_get_user_agent_clause(client_, clause, sizeof clause);
  request.setRawHeader("User-Agent", (userAgent() + " " + QString::fromUtf8(clause)).toUtf8());
  request.setTransferTimeout(30000);
  if (!post.isEmpty()) {
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      content_type.isEmpty() ? QStringLiteral("application/x-www-form-urlencoded") : content_type);
  }
  net_.send(request, post, this, [done](const Network::Result& r) {
    // No HTTP answer at all (offline, timeout): rc_client retries those later.
    done(r.status ? r.status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR, r.data);
  });
}

bool Achievements::loggedIn() const { return rc_client_get_user_info(client_) != nullptr; }

QString Achievements::userName() const {
  const rc_client_user_t* u = rc_client_get_user_info(client_);
  return u ? QString::fromUtf8(u->display_name) : QString();
}

int Achievements::score() const {
  const rc_client_user_t* u = rc_client_get_user_info(client_);
  return u ? static_cast<int>(u->score_softcore) : 0;
}

QString Achievements::token() const {
  const rc_client_user_t* u = rc_client_get_user_info(client_);
  return u && u->token ? QString::fromUtf8(u->token) : QString();
}

void Achievements::setBusy(bool b) {
  if (b == busy_) return;
  busy_ = b;
  emit busyChanged();
}

void Achievements::login(const QString& user, const QString& password) {
  if (user.trimmed().isEmpty() || password.isEmpty()) {
    emit loginFailed("Type your RetroAchievements user name and password");
    return;
  }
  setBusy(true);
  rc_client_begin_login_with_password(
      client_, user.trimmed().toUtf8().constData(), password.toUtf8().constData(),
      [](int result, const char* error, rc_client_t* client, void*) {
        Achievements* a = self_of(client);
        a->setBusy(false);
        if (result != RC_OK) {
          emit a->loginFailed(error && *error ? QString::fromUtf8(error) : QStringLiteral("Could not sign in"));
          return;
        }
        emit a->userChanged();
        emit a->tokenChanged();
        emit a->message("Signed in to RetroAchievements as " + a->userName());
      },
      nullptr);
}

void Achievements::loginWithToken(const QString& user, const QString& token) {
  if (user.isEmpty() || token.isEmpty()) return;
  setBusy(true);
  rc_client_begin_login_with_token(
      client_, user.toUtf8().constData(), token.toUtf8().constData(),
      [](int result, const char* error, rc_client_t* client, void*) {
        Achievements* a = self_of(client);
        a->setBusy(false);
        if (result == RC_OK) {
          emit a->userChanged();
          return;
        }
        // An expired or revoked token: forget it; a network failure: keep it for the next start.
        if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN) emit a->tokenChanged();
        emit a->loginFailed(error && *error ? QString::fromUtf8(error) : QStringLiteral("Could not sign in"));
      },
      nullptr);
}

void Achievements::logout() {
  stopGame();
  rc_client_logout(client_);
  emit userChanged();
  emit tokenChanged();
}

void Achievements::setGame(bool active, const QString& status) {
  game_active_ = active;
  game_status_ = status;
  emit gameChanged();
}

QString Achievements::loginName() const {
  const rc_client_user_t* u = rc_client_get_user_info(client_);
  return u && u->username ? QString::fromUtf8(u->username) : QString();
}

void Achievements::beforeLoad() { frames_on_ = false; }

void Achievements::loadFailed() { frames_on_ = has_game_; }

void Achievements::startGame(const QString& system_id, const QString& path, bool modded) {
  frames_on_ = false;
  has_game_ = false;
  // The game is no longer active *before* its list goes: whoever keeps the list on
  // a signal (the library) must never see an active game with an empty list.
  game_active_ = false;
  rc_client_unload_game(client_);
  unlocked_ = total_ = 0;
  emit progressChanged();
  system_ = system_id;
  if (!loggedIn()) return setGame(false, QString());
  const int console = console_id(system_id);
  if (console == 0) return setGame(false, "No achievements for this console yet");
  if (modded) return setGame(false, "Achievements are off while mods are on");
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return setGame(false, QString());
  const QByteArray data = f.readAll();  // the file as it is: RetroAchievements identifies games by it
  nes_mirrors_ = system_id == "nes";
  snes_map_ = system_id == "snes";
  regions_dirty_ = true;
  setGame(false, "Looking for achievements...");
  has_game_ = true;
  frames_on_ = true;  // (rc_client evaluates nothing until the game is loaded)
  rc_client_begin_identify_and_load_game(
      client_, static_cast<uint32_t>(console), path.toUtf8().constData(),
      reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()),
      [](int result, const char* error, rc_client_t* client, void*) {
        Achievements* a = self_of(client);
        if (result != RC_OK) {
          a->setGame(false, result == RC_NO_GAME_LOADED || !error
                                ? QStringLiteral("RetroAchievements does not know this game (or this version of it)")
                                : QString::fromUtf8(error));
          return;
        }
        a->updateProgress();
        a->logAchievements();
        const rc_client_game_t* game = rc_client_get_game_info(client);
        a->setGame(a->total_ > 0, a->total_ > 0 ? QString() : QStringLiteral("This game has no achievements yet"));
        if (a->total_ > 0)
          emit a->message(QString("%1: %2 of %3 achievements unlocked")
                              .arg(QString::fromUtf8(game ? game->title : ""))
                              .arg(a->unlocked_)
                              .arg(a->total_));
      },
      nullptr);
}

void Achievements::stopGame() {
  frames_on_ = false;
  has_game_ = false;
  const bool was_active = game_active_;
  game_active_ = false;  // (before the list goes: see startGame)
  rc_client_unload_game(client_);
  unlocked_ = total_ = 0;
  emit progressChanged();
  if (was_active || !game_status_.isEmpty()) setGame(false, QString());
}

void Achievements::reset() { rc_client_reset(client_); }

void Achievements::idle() { rc_client_idle(client_); }

void Achievements::doFrame(Console& console) {
  if (!frames_on_) return;
  const std::vector<MemoryRegion> now = console.memory_regions();
  std::vector<std::pair<const void*, size_t>> seen;
  seen.reserve(now.size());
  for (const MemoryRegion& r : now) seen.emplace_back(r.data, r.size);
  if (seen != seen_) regions_dirty_ = true;
  if (regions_dirty_.exchange(false)) {
    seen_ = std::move(seen);
    regions_.clear();
    QString map;
    for (const MemoryRegion& r : now) {
      if (!r.data) continue;
      // RetroAchievements' own address map: the console's for the NES; for the
      // SNES, work RAM from 0 and cartridge RAM from $020000.
      if (snes_map_) {
        if (r.id == "wram") regions_.push_back({0x000000, static_cast<u32>(r.size), r.data});
        else if (r.id == "sram") regions_.push_back({0x020000, static_cast<u32>(std::min<size_t>(r.size, 0x80000)), r.data});
      } else if (r.mapped) {
        regions_.push_back({r.address, static_cast<u32>(r.size), r.data});
      }
    }
    for (const Region& r : regions_) map += QString(" $%1-$%2").arg(r.address, 6, 16, QChar('0')).arg(r.address + r.size - 1, 6, 16, QChar('0'));
    qInfo("achievements: memory for RetroAchievements:%s", qPrintable(map));
  }
  rc_client_do_frame(client_);
}

void Achievements::updateProgress() {
  rc_client_user_game_summary_t summary{};
  rc_client_get_user_game_summary(client_, &summary);
  unlocked_ = static_cast<int>(summary.num_unlocked_achievements);
  total_ = static_cast<int>(summary.num_core_achievements);
  emit progressChanged();
  emit userChanged();  // (the score moved)
}

// Every achievement of the game and its state, to nukora.log: when one does not
// unlock, this says whether it was already unlocked, active, or disabled.
void Achievements::logAchievements() const {
  rc_client_achievement_list_t* list =
      rc_client_create_achievement_list(client_, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
  if (!list) return;
  for (uint32_t b = 0; b < list->num_buckets; ++b)
    for (uint32_t i = 0; i < list->buckets[b].num_achievements; ++i) {
      const rc_client_achievement_t* ach = list->buckets[b].achievements[i];
      const char* state = ach->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED  ? "DISABLED (unsupported)"
                          : ach->state == RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED ? "unlocked"
                          : ach->state == RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE   ? "active"
                                                                               : "inactive";
      qInfo("achievement %u \"%s\" (%s): %s", ach->id, ach->title, ach->description, state);
    }
  rc_client_destroy_achievement_list(list);
}

QVariantList Achievements::achievementList() const {
  QVariantList out;
  rc_client_achievement_list_t* list =
      rc_client_create_achievement_list(client_, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
  if (!list) return out;
  for (uint32_t b = 0; b < list->num_buckets; ++b)
    for (uint32_t i = 0; i < list->buckets[b].num_achievements; ++i) {
      const rc_client_achievement_t* ach = list->buckets[b].achievements[i];
      const bool unlocked = ach->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
      const char* badge = unlocked ? ach->badge_url : ach->badge_locked_url;
      out << QVariantMap{{"id", ach->id},
                         {"title", QString::fromUtf8(ach->title)},
                         {"description", QString::fromUtf8(ach->description)},
                         {"points", ach->points},
                         {"unlocked", unlocked},
                         {"disabled", ach->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED},
                         {"unlockTime", static_cast<qint64>(ach->unlock_time)},
                         {"badge", badge ? QString::fromUtf8(badge) : QString()},
                         {"badgeUnlocked", ach->badge_url ? QString::fromUtf8(ach->badge_url) : QString()},
                         {"badgeLocked", ach->badge_locked_url ? QString::fromUtf8(ach->badge_locked_url) : QString()},
                         {"progress", QString::fromUtf8(ach->measured_progress)}};
    }
  rc_client_destroy_achievement_list(list);
  std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
    return a.toMap().value("unlocked").toBool() > b.toMap().value("unlocked").toBool();
  });
  return out;
}

}  // namespace emu::frontend
