// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Qt's keys and the picture's placement on screen, as plain functions (unit-tested
// in tests/qt_shell_test.cpp).
#include <QKeyEvent>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <algorithm>
#include <cmath>

#include "frontend/keys.h"

namespace emu::frontend {

// Right Shift (the NES Select key) by its native code: Qt itself has only
// Qt::Key_Shift for both. Where the platform reports neither code, any Shift counts.
inline bool is_right_shift(quint32 scan_code, quint32 virtual_key) {
#if defined(Q_OS_WIN)
  (void)virtual_key;
  return scan_code == 0x36 || scan_code == 0;  // 0x2A is the left one
#elif defined(Q_OS_MACOS)
  (void)scan_code;
  return virtual_key == 0x3C || virtual_key == 0;  // kVK_RightShift; 0x38 is the left one
#else
  (void)virtual_key;
  return scan_code == 62 || scan_code == 0;  // X11 / evdev+8; 50 is the left one
#endif
}

// The game keys and the hold-to-fast-forward key. The other hotkeys (F5, P...)
// are window shortcuts in Main.qml.
inline Key key_from_qt(int qt_key, quint32 scan_code = 0, quint32 virtual_key = 0) {
  switch (qt_key) {
    case Qt::Key_Up: return Key::Up;
    case Qt::Key_Down: return Key::Down;
    case Qt::Key_Left: return Key::Left;
    case Qt::Key_Right: return Key::Right;
    case Qt::Key_W: return Key::W;
    case Qt::Key_A: return Key::A;
    case Qt::Key_S: return Key::S;
    case Qt::Key_D: return Key::D;
    case Qt::Key_Z: return Key::Z;
    case Qt::Key_X: return Key::X;
    case Qt::Key_C: return Key::C;
    case Qt::Key_V: return Key::V;
    case Qt::Key_Q: return Key::Q;
    case Qt::Key_E: return Key::E;
    case Qt::Key_Return:
    case Qt::Key_Enter: return Key::Return;
    case Qt::Key_Shift: return is_right_shift(scan_code, virtual_key) ? Key::RShift : Key::Unknown;
    case Qt::Key_Tab: return Key::Tab;
    default: return Key::Unknown;
  }
}

// Where the picture goes in an item of size `item` (logical pixels): centred,
// with the display size's shape. With `integer`, each picture pixel covers a
// whole number of *physical* pixels (dpr = device pixels per logical pixel),
// so pixels stay even on a 150% screen too; when even 1x does not fit, it
// falls back to plain fitting.
inline QRectF picture_rect(QSizeF item, QSize display, qreal dpr, bool integer) {
  if (display.isEmpty() || item.isEmpty()) return {};
  if (dpr <= 0) dpr = 1;
  const qreal fit = std::min(item.width() / display.width(), item.height() / display.height());
  qreal scale = fit;
  if (integer) {
    const qreal physical = std::floor(fit * dpr + 1e-6);
    if (physical >= 1) scale = physical / dpr;
  }
  const QSizeF size(display.width() * scale, display.height() * scale);
  // Snap the corner to a physical pixel too, or every pixel straddles two.
  const qreal x = std::floor((item.width() - size.width()) / 2 * dpr) / dpr;
  const qreal y = std::floor((item.height() - size.height()) / 2 * dpr) / dpr;
  return {QPointF(x, y), size};
}

// Display sync: how many emulated frames to run at this screen refresh. When
// the two rates are within kVsyncLock of each other (60 Hz screens for a
// 60.0988 Hz NES), exactly one: the sound's rate control (up to 0.5%) absorbs
// the difference, and every frame is shown exactly once. Otherwise (144 Hz...)
// frames are spread over refreshes, carrying the remainder in `carry`.
constexpr double kVsyncLock = 0.004;
inline int frames_for_vsync(double refresh_hz, double core_hz, double& carry) {
  if (refresh_hz <= 0 || core_hz <= 0) return 1;
  if (std::abs(refresh_hz / core_hz - 1) < kVsyncLock) {
    carry = 0;
    return 1;
  }
  carry += core_hz / refresh_hz;
  const int n = static_cast<int>(carry);
  carry -= n;
  return n;
}

}  // namespace emu::frontend
