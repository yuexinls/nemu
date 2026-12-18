// Copyright (c) 2026 Nukora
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

// Left or right modifier, by native code (Qt has one Qt::Key_Shift for both).
// Windows: scan codes (0x100 = extended); X11/Wayland: evdev + 8; macOS:
// virtual key codes. Without native codes (synthetic events, tests): Shift
// counts as Right Shift (the default Select), Ctrl and Alt as the left ones.
inline Key modifier_from_native(int qt_key, quint32 scan_code, quint32 virtual_key) {
  const bool shift = qt_key == Qt::Key_Shift, ctrl = qt_key == Qt::Key_Control, alt = qt_key == Qt::Key_Alt || qt_key == Qt::Key_AltGr;
#if defined(Q_OS_WIN)
  (void)virtual_key;
  const quint32 code = scan_code;
  const bool right = shift ? code == 0x36 : (code & 0x100) != 0;  // RShift is not "extended"; RCtrl/RAlt are
  const bool known = code != 0;
#elif defined(Q_OS_MACOS)
  (void)scan_code;
  const quint32 code = virtual_key;
  const bool right = code == 0x3C || code == 0x3E || code == 0x3D;  // kVK_RightShift/RightControl/RightOption
  const bool known = code != 0;
#else
  (void)virtual_key;
  const quint32 code = scan_code;
  const bool right = code == 62 || code == 105 || code == 108;  // RShift, RCtrl, RAlt
  const bool known = code != 0;
#endif
  if (qt_key == Qt::Key_AltGr) return Key::RAlt;
  if (shift) return !known || right ? Key::RShift : Key::LShift;
  if (ctrl) return known && right ? Key::RCtrl : Key::LCtrl;
  if (alt) return known && right ? Key::RAlt : Key::LAlt;
  return Key::Unknown;
}

// Kept for the tests and callers of M11: true for Right Shift.
inline bool is_right_shift(quint32 scan_code, quint32 virtual_key) {
  return modifier_from_native(Qt::Key_Shift, scan_code, virtual_key) == Key::RShift;
}

// Qt's key (as printed on the user's keyboard) to the frontend's.
inline Key key_from_qt(int qt_key, quint32 scan_code = 0, quint32 virtual_key = 0,
                       Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  const bool keypad = modifiers.testFlag(Qt::KeypadModifier);
  if (qt_key >= Qt::Key_A && qt_key <= Qt::Key_Z) return static_cast<Key>(static_cast<int>(Key::A) + (qt_key - Qt::Key_A));
  if (qt_key >= Qt::Key_0 && qt_key <= Qt::Key_9)
    return static_cast<Key>(static_cast<int>(keypad ? Key::Keypad0 : Key::Num0) + (qt_key - Qt::Key_0));
  if (qt_key >= Qt::Key_F1 && qt_key <= Qt::Key_F12) return static_cast<Key>(static_cast<int>(Key::F1) + (qt_key - Qt::Key_F1));
  switch (qt_key) {
    case Qt::Key_Up: return Key::Up;
    case Qt::Key_Down: return Key::Down;
    case Qt::Key_Left: return Key::Left;
    case Qt::Key_Right: return Key::Right;
    case Qt::Key_Return: return Key::Return;
    case Qt::Key_Enter: return keypad ? Key::KeypadEnter : Key::Return;
    case Qt::Key_Escape: return Key::Escape;
    case Qt::Key_Tab: return Key::Tab;
    case Qt::Key_Space: return Key::Space;
    case Qt::Key_Backspace: return Key::Backspace;
    case Qt::Key_Insert: return Key::Insert;
    case Qt::Key_Delete: return Key::Delete;
    case Qt::Key_Home: return Key::Home;
    case Qt::Key_End: return Key::End;
    case Qt::Key_PageUp: return Key::PageUp;
    case Qt::Key_PageDown: return Key::PageDown;
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Alt:
    case Qt::Key_AltGr: return modifier_from_native(qt_key, scan_code, virtual_key);
    case Qt::Key_Minus: return keypad ? Key::KeypadMinus : Key::Minus;
    case Qt::Key_Plus: return keypad ? Key::KeypadPlus : Key::Equals;
    case Qt::Key_Equal: return Key::Equals;
    case Qt::Key_Asterisk: return keypad ? Key::KeypadMultiply : Key::Unknown;
    case Qt::Key_Slash: return keypad ? Key::KeypadDivide : Key::Slash;
    case Qt::Key_Period: return keypad ? Key::KeypadPeriod : Key::Period;
    case Qt::Key_Comma: return Key::Comma;
    case Qt::Key_BracketLeft: return Key::LeftBracket;
    case Qt::Key_BracketRight: return Key::RightBracket;
    case Qt::Key_Backslash: return Key::Backslash;
    case Qt::Key_Semicolon: return Key::Semicolon;
    case Qt::Key_Apostrophe: return Key::Apostrophe;
    case Qt::Key_QuoteLeft: return Key::Grave;
    default: return Key::Unknown;
  }
}

// Where the picture goes in an item of size `item` (logical pixels): centred,
// with the display size's shape, stretched horizontally by `pixel_aspect` (the
// TV shape: 8/7 for the NES; 1 = square pixels). With `integer`, each picture
// pixel is a whole number of *physical* pixels tall (dpr = device pixels per
// logical pixel), and as wide too for square pixels, so pixels stay even on a
// 150% screen; when even 1x does not fit, it falls back to plain fitting.
inline QRectF picture_rect(QSizeF item, QSize display, qreal dpr, bool integer, qreal pixel_aspect = 1.0) {
  if (display.isEmpty() || item.isEmpty()) return {};
  if (dpr <= 0) dpr = 1;
  if (pixel_aspect <= 0) pixel_aspect = 1;
  const qreal shown_w = display.width() * pixel_aspect;
  const qreal fit = std::min(item.width() / shown_w, item.height() / display.height());
  qreal scale = fit;
  if (integer) {
    const qreal physical = std::floor(fit * dpr + 1e-6);
    if (physical >= 1) scale = physical / dpr;
  }
  const QSizeF size(shown_w * scale, display.height() * scale);
  // Snap the corner to a physical pixel too, or every pixel straddles two.
  const qreal x = std::floor((item.width() - size.width()) / 2 * dpr) / dpr;
  const qreal y = std::floor((item.height() - size.height()) / 2 * dpr) / dpr;
  return {QPointF(x, y), size};
}

// Display sync: how many emulated frames to run at this present, given how
// many screen refreshes passed since the last one (`refreshes`: measured from
// the clock; 1 when presents keep up with the screen). A count close to a whole
// number is taken as that number (vsync), so a missed refresh is caught up
// instead of slowing the game down. When the two rates are within kVsyncLock
// of each other (60 Hz screens for a 60.0988 Hz NES), exactly one frame per
// refresh: the sound's rate control (up to 0.5%) absorbs the difference, and
// every frame is shown exactly once. Otherwise (144 Hz, 180 Hz...) frames are
// spread over refreshes, carrying the remainder in `carry`. At most
// kMaxFramesPerPresent at once (a long stall is not caught up).
constexpr double kVsyncLock = 0.004;
constexpr int kMaxFramesPerPresent = 3;
inline int frames_for_vsync(double refresh_hz, double core_hz, double& carry, double refreshes = 1.0) {
  if (refresh_hz <= 0 || core_hz <= 0) return 1;
  if (refreshes <= 0) return 0;
  const double whole = std::round(refreshes);
  if (std::abs(refreshes - whole) < 0.25) refreshes = whole;  // on the vsync grid
  if (std::abs(refresh_hz / core_hz - 1) < kVsyncLock) {
    carry = 0;
    return std::min(static_cast<int>(refreshes), kMaxFramesPerPresent);
  }
  carry += refreshes * core_hz / refresh_hz;
  int n = static_cast<int>(carry);
  carry -= n;
  if (n > kMaxFramesPerPresent) {
    n = kMaxFramesPerPresent;
    carry = 0;
  }
  return n;
}

}  // namespace emu::frontend
