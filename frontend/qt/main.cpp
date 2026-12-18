// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The Qt 6 Quick shell: one window with menus and the game drawn by the scene
// graph; SDL only for sound and gamepads (no SDL window).
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QQuickStyle>
#include <QUrl>
#include <cstdio>

#include "common/core_registry.h"
#include "frontend/cores.h"
#include "frontend/paths.h"
#include "frontend/qt/achievements.h"
#include "frontend/qt/backend.h"
#include "frontend/qt/game_list_model.h"
#include "frontend/qt/library.h"
#include "frontend/qt/log_file.h"
#include "frontend/qt/metadata.h"
#include "frontend/qt/screenshots.h"
#include "frontend/qt/settings.h"
#include "frontend/sdl/sdl_audio.h"
#include "frontend/sdl/sdl_gamepads.h"

Q_IMPORT_QML_PLUGIN(NukoraPlugin)  // the static QML module "Nukora"

using namespace emu::frontend;
using emu::CoreRegistry;

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName("Nukora");
  QGuiApplication::setApplicationVersion(emu::kNukoraRelease);
  QGuiApplication::setWindowIcon(QIcon(":/qt/qml/Nukora/icons/nukora.png"));  // (the .exe's own icon: nukora.rc)  // (no organization: QStandardPaths would add a folder level)
  if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");

  QCommandLineParser parser;
  parser.setApplicationDescription("Nukora - an accuracy-first emulator for Nintendo consoles");
  parser.addHelpOption();
  const QCommandLineOption fullscreen("fullscreen", "Start in fullscreen.");
  const QCommandLineOption stretch("stretch", "Fill the window instead of whole-pixel scaling.");
  const QCommandLineOption mute("mute", "Start with the sound off.");
  const QCommandLineOption no_pace("no-pace", "Run as fast as possible.");
  const QCommandLineOption set("set", "Core option ID to choice N, e.g. --set mmc3_irq=1.", "ID=N");
  const QCommandLineOption data_dir_opt("data-dir",
                                        "Where Nukora keeps saves, states, screenshots, the library and settings "
                                        "(default: %APPDATA%\\Nukora on Windows, ~/.local/share/Nukora on Linux; "
                                        "a \"data\" folder beside the program if a portable.txt file is there).",
                                        "DIR");
  parser.addOptions({fullscreen, stretch, mute, no_pace, set, data_dir_opt});
  parser.addPositionalArgument("game", "The game to start (optional).");
  parser.process(app);

  QString data_dir = parser.value(data_dir_opt);
  if (data_dir.isEmpty())  // portable mode: portable.txt beside the program
    data_dir = QString::fromStdString(portable_data_dir(QCoreApplication::applicationDirPath().toStdString()));
  std::string adopt_note;
  if (data_dir.isEmpty())  // (the default folder; a pre-rename "Nemu" one moves to it)
    data_dir = QString::fromStdString(adopt_legacy_data_dir(default_data_dir(), adopt_note));
  if (data_dir.isEmpty()) data_dir = QDir::current().filePath("nukora-data");  // (no home folder at all)
  data_dir = QDir::cleanPath(QDir(data_dir).absolutePath());
  install_log_file(data_dir);
  if (!adopt_note.empty()) qInfo("data folder: %s", adopt_note.c_str());
  QDir(data_dir).mkpath("firmware");  // (where the player puts chip firmware: dsp1b.rom...)
  qInfo("Nukora %s, data in %s", emu::kNukoraRelease, qPrintable(data_dir));
  Settings settings(QDir(data_dir).filePath("settings.ini"));

  Backend::Options options;
  options.data_dir = data_dir.toStdString();
  options.organized = true;
  options.import_beside_game = true;
  options.mute = parser.isSet(mute) || settings.boolValue("audio/mute", false);
  options.pace = !parser.isSet(no_pace);
  for (const QString& kv : parser.values(set)) {
    const qsizetype eq = kv.indexOf('=');
    bool ok = false;
    const int choice = eq > 0 ? kv.mid(eq + 1).toInt(&ok) : 0;
    if (!ok) {
      std::fprintf(stderr, "--set wants ID=N, e.g. --set mmc3_irq=1\n");
      return 2;
    }
    options.core_options.emplace_back(kv.left(eq).toStdString(), choice);
  }

  CoreRegistry registry;
  register_cores(registry);
  SdlAudio audio;
  SdlGamepads pads;
  Achievements achievements;  // (before the backend: its emulation thread uses it until the end)
  Backend backend(audio, registry, options, &pads);
  backend.setAchievements(&achievements);
  QObject::connect(&achievements, &Achievements::tokenChanged, [&] {  // the token, never the password
    settings.setValue("achievements/user", achievements.loginName());
    settings.setValue("achievements/token", achievements.token());
    settings.sync();
  });
  achievements.loginWithToken(settings.value("achievements/user").toString(), settings.value("achievements/token").toString());
  backend.setSlot(settings.intValue("states/slot", 1));  // (before QML: no "Slot N" message)
  backend.setVolume(settings.intValue("audio/volume", 100));
  if (settings.boolValue("video/noSpriteLimit", false)) backend.setNoSpriteLimit(true);  // (else --set may have chosen)
  const QString bindings = settings.value("input/bindings").toString();
  if (!bindings.isEmpty()) backend.setBindingsText(bindings);

  Library library(registry, data_dir);
  QString library_error;
  const bool library_ok = library.open(&library_error);
  GameListModel games(library_ok ? &library : nullptr);
  ScreenshotModel screenshots(data_dir);
  Metadata metadata(library_ok ? &library : nullptr, data_dir);
  metadata.setEnabled(settings.boolValue("library/downloadArt", true));
  if (library_ok) {
    backend.setLibrary(&library);
    library.rescan();  // games added or removed while Nukora was closed
  }

  QQmlApplicationEngine engine;  // after the backend: destroyed before it
  engine.addImportPath("qrc:/qt/qml");
  engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)},
                               {"library", QVariant::fromValue(library_ok ? &library : nullptr)},
                               {"games", QVariant::fromValue(library_ok ? &games : nullptr)},
                               {"settings", QVariant::fromValue(&settings)},
                               {"metadata", QVariant::fromValue(library_ok ? &metadata : nullptr)},
                               {"achievements", QVariant::fromValue(&achievements)},
                               {"screenshots", QVariant::fromValue(&screenshots)},
                               {"libraryError", library_error},
                               {"startFullscreen", parser.isSet(fullscreen)},
                               {"integerScale", !parser.isSet(stretch)}});
  engine.load(QUrl("qrc:/qt/qml/Nukora/Main.qml"));
  if (engine.rootObjects().isEmpty()) return 1;

  const QStringList args = parser.positionalArguments();
  if (!args.isEmpty()) backend.openFile(args.first());
  return QGuiApplication::exec();
}
