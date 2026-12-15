// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The Qt shell end to end, headless (QT_QPA_PLATFORM=offscreen, software
// scene graph): the real Main.qml and Backend, a game loaded, the window
// grabbed and compared pixel by pixel with the emulator's frame; keys, menus'
// shortcuts, errors; plus the plain helpers in qt_keys.h.
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <filesystem>

#include "common/core_registry.h"
#include "common/tests/test_util.h"
#include "frontend/cores.h"
#include "frontend/qt/backend.h"
#include "frontend/qt/emulator_view.h"
#include "frontend/qt/qt_keys.h"

Q_IMPORT_QML_PLUGIN(NemuPlugin)  // the static QML module "Nemu"

using namespace emu::frontend;
using emu::CoreRegistry;
using emu::Role;
using emu::u32;
using emu::u64;

namespace {

void helpers() {
  // Whole-pixel scaling: 3x fits 800x720 exactly in height.
  QRectF r = picture_rect({800, 720}, {256, 240}, 1.0, true);
  CHECK(r == QRectF(16, 0, 768, 720));
  r = picture_rect({800, 719}, {256, 240}, 1.0, true);  // a pixel short: 2x
  CHECK(r == QRectF(144, 119, 512, 480));
  r = picture_rect({800, 719}, {256, 240}, 1.0, false);  // stretch: fills the height
  CHECK(qFuzzyCompare(r.height(), 719.0) && qFuzzyCompare(r.width(), 256.0 * 719 / 240));
  // 150%: 1000x900 logical = 1500x1350 physical -> 5x (1280x1200 physical).
  r = picture_rect({1000, 900}, {256, 240}, 1.5, true);
  CHECK(qFuzzyCompare(r.width() * 1.5, 1280.0) && qFuzzyCompare(r.height() * 1.5, 1200.0));
  CHECK(qFuzzyCompare(r.x() * 1.5, std::floor(r.x() * 1.5)));  // corner on a physical pixel
  r = picture_rect({100, 100}, {256, 240}, 1.0, true);  // too small for 1x: fit
  CHECK(r.width() <= 100 && r.height() <= 100 && r.width() > 99);
  CHECK(picture_rect({0, 0}, {256, 240}, 1.0, true).isEmpty());
  CHECK(picture_rect({100, 100}, {0, 0}, 1.0, true).isEmpty());
  r = picture_rect({512, 448}, {512, 448}, 1.0, true);  // another display size (SNES hi-res)
  CHECK(r == QRectF(0, 0, 512, 448));

  // Display sync: 60 Hz and 59.94 Hz screens lock 1:1 to the NES's 60.0988 Hz;
  // 144 Hz spreads 60.0988 frames over 144 refreshes; 50 Hz runs 6 in 5.
  double carry = 0;
  CHECK(frames_for_vsync(60.0, 60.0988, carry) == 1);
  CHECK(frames_for_vsync(59.94, 60.0988, carry) == 1);
  int total = 0;
  carry = 0;
  for (int i = 0; i < 144; ++i) {
    const int n = frames_for_vsync(144.0, 60.0988, carry);
    CHECK(n == 0 || n == 1);
    total += n;
  }
  CHECK(total == 60);  // 60.0988 per second: 60 whole ones, the rest carried
  total = 0;
  carry = 0;
  for (int i = 0; i < 50; ++i) total += frames_for_vsync(50.0, 60.0988, carry);
  CHECK(total == 60);
  carry = 0;
  CHECK(frames_for_vsync(0, 60.0988, carry) == 1);  // unknown refresh: one per swap

  CHECK(key_from_qt(Qt::Key_X) == Key::X);
  CHECK(key_from_qt(Qt::Key_Z) == Key::Z);
  CHECK(key_from_qt(Qt::Key_Left) == Key::Left);
  CHECK(key_from_qt(Qt::Key_Enter) == Key::Return);
  CHECK(key_from_qt(Qt::Key_Return) == Key::Return);
  CHECK(key_from_qt(Qt::Key_Tab) == Key::Tab);
  CHECK(key_from_qt(Qt::Key_F5) == Key::Unknown);  // a shortcut, not a game key
  CHECK(key_from_qt(Qt::Key_Shift, 0, 0) == Key::RShift);  // no native code: any Shift
#if defined(Q_OS_WIN)
  CHECK(key_from_qt(Qt::Key_Shift, 0x36, 0) == Key::RShift);
  CHECK(key_from_qt(Qt::Key_Shift, 0x2A, 0) == Key::Unknown);
#elif !defined(Q_OS_MACOS)
  CHECK(key_from_qt(Qt::Key_Shift, 62, 0) == Key::RShift);
  CHECK(key_from_qt(Qt::Key_Shift, 50, 0) == Key::Unknown);
#endif
}

template <typename F>
bool wait_for(F done, int ms = 5000) {
  for (int waited = 0; waited < ms; waited += 10) {
    if (done()) return true;
    QTest::qWait(10);
  }
  return done();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: qt_shell_test nestest.nes\n");
    return 2;
  }
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
  QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
  QGuiApplication app(argc, argv);
  helpers();

  QTemporaryDir dir;
  const std::string game = (std::filesystem::path(dir.path().toStdString()) / "game.nes").string();
  std::filesystem::copy_file(argv[1], game);

  CoreRegistry registry;
  register_cores(registry);
  AudioOutput silent;  // the defaults: no sound device
  Backend::Options options;
  options.pace = false;
  Backend backend(silent, registry, options);
  QSignalSpy messages(&backend, &Backend::message);
  QSignalSpy errors(&backend, &Backend::error);

  QQmlApplicationEngine engine;
  engine.addImportPath("qrc:/qt/qml");
  engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
  engine.load(QUrl("qrc:/qt/qml/Nemu/Main.qml"));
  CHECK(engine.rootObjects().size() == 1);
  if (engine.rootObjects().isEmpty()) return test_exit_code("qt_shell_test");
  auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
  CHECK(window != nullptr);
  auto* view = window->findChild<EmulatorView*>("view");
  CHECK(view != nullptr);
  if (!window || !view) return test_exit_code("qt_shell_test");
  window->resize(800, 720 + (window->height() - static_cast<int>(view->height())));
  CHECK(QTest::qWaitForWindowExposed(window));
  window->requestActivate();  // shortcuts and keys need the focus
  CHECK(QTest::qWaitForWindowActive(window));
  CHECK(window->title() == "Nemu");
  CHECK(window->activeFocusItem() == view);

  // Load and let it run: the picture fills the view's height at 3x.
  CHECK(backend.openUrl(QUrl::fromLocalFile(QString::fromStdString(game))));
  CHECK(backend.hasGame() && backend.gameName() == "game");
  CHECK(backend.systemName() == "Nintendo Entertainment System");
  CHECK(wait_for([&] { return backend.frame().serial > 30; }));
  CHECK(wait_for([&] { return window->title().startsWith("Nemu - game"); }));
  CHECK(view->pictureRect() == QRectF(16, 0, 768, 720));
  CHECK(!backend.displaySync());  // the software renderer has no vsync: the emulation keeps its own time

  // Pause, so the frame and the screen hold still, then compare: every NES
  // pixel must be on screen exactly (3x3 blocks, nearest-neighbour).
  QTest::keyClick(window, Qt::Key_P);
  CHECK(backend.paused());
  QTest::qWait(100);
  const u64 serial = backend.frame().serial;
  CHECK(wait_for([&] {
    QTest::qWait(50);
    return backend.frame().serial == serial;
  }));
  QTest::qWait(2500);  // the "Paused" toast covers the bottom of the picture for 2 s
  window->update();
  QTest::qWait(100);
  const QImage shot = window->grabWindow().convertToFormat(QImage::Format_RGB32);
  const FrameCopy& f = backend.frame();
  const QPointF origin = view->mapToScene(view->pictureRect().topLeft());
  CHECK(f.width == 256 && f.height == 240);
  int mismatches = 0, lit = 0;
  for (int y = 0; y < f.height; y += 3)
    for (int x = 0; x < f.width; ++x) {
      const u32 want = f.pixels[static_cast<size_t>(y) * 256 + static_cast<size_t>(x)] & 0xffffff;
      const QPoint at(static_cast<int>(origin.x()) + 3 * x + 1, static_cast<int>(origin.y()) + 3 * y + 1);
      if ((shot.pixel(at) & 0xffffff) != want) ++mismatches;
      if (want != (f.pixels[0] & 0xffffff)) ++lit;
    }
  CHECK_EQ(mismatches, 0);
  CHECK(lit > 100);  // nestest's menu text is on screen, not a blank frame
  const QPoint border(static_cast<int>(origin.x()) - 4, 360);  // the black bars beside it
  CHECK((shot.pixel(border) & 0xffffff) == 0);
  QTest::keyClick(window, Qt::Key_P);
  CHECK(!backend.paused());

  // Game keys reach the input mapper through the view; focus loss lets go.
  QTest::keyPress(window, Qt::Key_X);
  CHECK(backend.input().held(0, Role::A));
  QTest::keyRelease(window, Qt::Key_X);
  CHECK(!backend.input().held(0, Role::A));
  QTest::keyPress(window, Qt::Key_Left);
  CHECK(backend.input().held(0, Role::Left));
  backend.setWindowActive(false);
  CHECK(!backend.input().held(0, Role::Left));
  backend.setWindowActive(true);
  QTest::keyPress(window, Qt::Key_Tab);
  CHECK(backend.fastForward());
  QTest::keyRelease(window, Qt::Key_Tab);
  CHECK(!backend.fastForward());

  // Shortcuts: slot 3, save a state there, load it back.
  messages.clear();
  QTest::keyClick(window, Qt::Key_3);
  CHECK(backend.slot() == 3);
  QTest::keyClick(window, Qt::Key_F5);
  CHECK(wait_for([&] { return std::filesystem::exists(dir.filePath("game.state3").toStdString()); }));
  QTest::keyClick(window, Qt::Key_F8);
  CHECK(wait_for([&] {
    for (const auto& m : messages)
      if (m.first().toString() == "State loaded (slot 3)") return true;
    return false;
  }));
  // Mute toggles; integer scaling off fills the height... and the width stays in shape.
  QTest::keyClick(window, Qt::Key_M);
  CHECK(backend.muted());
  view->setIntegerScale(false);
  window->resize(window->width(), window->height() + 50);
  CHECK(wait_for([&] { return qFuzzyCompare(view->pictureRect().height(), view->height()); }));
  CHECK(qFuzzyCompare(view->pictureRect().width(), view->height() * 256 / 240));
  CHECK(errors.count() == 0);  // nothing went wrong so far

  // Display sync's decisions, with presents simulated: on once 30 presents
  // came one per refresh; off for good when they come far faster (no vsync).
  {
    u64 t = 1'000'000'000;
    const u64 steps_before = backend.session().steps();
    for (int i = 0; i < 29; ++i) backend.testSwap(t += 16'666'667, 60.0);
    CHECK(!backend.displaySync());  // not enough evidence yet
    for (int i = 0; i < 5; ++i) backend.testSwap(t += 16'666'667, 60.0);
    CHECK(backend.displaySync());
    CHECK(wait_for([&] { return backend.session().steps() > steps_before; }));  // still running
    backend.setPaused(true);  // paused: no ticks, the emulation's own clock
    backend.testSwap(t += 16'666'667, 60.0);
    CHECK(!backend.displaySync());
    backend.setPaused(false);
    for (int i = 0; i < 40; ++i) backend.testSwap(t += 16'666'667, 60.0);
    CHECK(backend.displaySync());
    for (int i = 0; i < 40; ++i) backend.testSwap(t += 1'000'000, 60.0);  // 1000 presents a second
    CHECK(!backend.displaySync());
    for (int i = 0; i < 60; ++i) backend.testSwap(t += 16'666'667, 60.0);
    CHECK(!backend.displaySync());  // latched off
  }

  // A bad file: an error for the user (a dialog), and the game keeps running.
  CHECK(!backend.openFile(dir.filePath("missing.nes")));
  CHECK(wait_for([&] { return errors.count() == 1; }));
  CHECK(errors.count() == 1 && errors.first().first().toString().startsWith("Cannot open"));
  CHECK(backend.hasGame() && backend.gameName() == "game");
  return test_exit_code("qt_shell_test");
}
