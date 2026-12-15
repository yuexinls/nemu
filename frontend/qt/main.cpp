// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The Qt 6 Quick shell: one window with menus and the game drawn by the scene
// graph; SDL only for sound and gamepads (no SDL window).
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QQuickStyle>
#include <QUrl>
#include <cstdio>

#include "common/core_registry.h"
#include "frontend/cores.h"
#include "frontend/qt/backend.h"
#include "frontend/sdl/sdl_audio.h"
#include "frontend/sdl/sdl_gamepads.h"

Q_IMPORT_QML_PLUGIN(NemuPlugin)  // the static QML module "Nemu"

using namespace emu::frontend;
using emu::CoreRegistry;

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName("Nemu");
  QGuiApplication::setOrganizationName("Nemu");
  if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");

  QCommandLineParser parser;
  parser.setApplicationDescription("Nemu - an accuracy-first emulator for Nintendo consoles");
  parser.addHelpOption();
  const QCommandLineOption fullscreen("fullscreen", "Start in fullscreen.");
  const QCommandLineOption stretch("stretch", "Fill the window instead of whole-pixel scaling.");
  const QCommandLineOption mute("mute", "Start with the sound off.");
  const QCommandLineOption no_pace("no-pace", "Run as fast as possible.");
  const QCommandLineOption set("set", "Core option ID to choice N, e.g. --set mmc3_irq=1.", "ID=N");
  parser.addOptions({fullscreen, stretch, mute, no_pace, set});
  parser.addPositionalArgument("game", "The game to start (optional).");
  parser.process(app);

  Backend::Options options;
  options.mute = parser.isSet(mute);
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
  Backend backend(audio, registry, options, &pads);

  QQmlApplicationEngine engine;  // after the backend: destroyed before it
  engine.addImportPath("qrc:/qt/qml");
  engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)},
                               {"startFullscreen", parser.isSet(fullscreen)},
                               {"integerScale", !parser.isSet(stretch)}});
  engine.load(QUrl("qrc:/qt/qml/Nemu/Main.qml"));
  if (engine.rootObjects().isEmpty()) return 1;

  const QStringList games = parser.positionalArguments();
  if (!games.isEmpty()) backend.openFile(games.first());
  return QGuiApplication::exec();
}
