// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The keyboard keys and gamepad buttons the frontend knows, each with a stable
// id (its enumerator's name, used in the settings file: "RShift") and a label
// for people ("Right Shift"). Physical keys: a key is where it is on a US
// layout (programs translate by scan code), so "Z" is the key left of X even
// on a French keyboard, where it is labelled W.
#include <string>

namespace emu::frontend {

// ENTRY(enumerator, label)
#define NUKORA_KEYS(ENTRY) \
  ENTRY(Unknown, "Unknown") \
  ENTRY(Up, "Up") \
  ENTRY(Down, "Down") \
  ENTRY(Left, "Left") \
  ENTRY(Right, "Right") \
  ENTRY(A, "A") \
  ENTRY(B, "B") \
  ENTRY(C, "C") \
  ENTRY(D, "D") \
  ENTRY(E, "E") \
  ENTRY(F, "F") \
  ENTRY(G, "G") \
  ENTRY(H, "H") \
  ENTRY(I, "I") \
  ENTRY(J, "J") \
  ENTRY(K, "K") \
  ENTRY(L, "L") \
  ENTRY(M, "M") \
  ENTRY(N, "N") \
  ENTRY(O, "O") \
  ENTRY(P, "P") \
  ENTRY(Q, "Q") \
  ENTRY(R, "R") \
  ENTRY(S, "S") \
  ENTRY(T, "T") \
  ENTRY(U, "U") \
  ENTRY(V, "V") \
  ENTRY(W, "W") \
  ENTRY(X, "X") \
  ENTRY(Y, "Y") \
  ENTRY(Z, "Z") \
  ENTRY(Num0, "0") \
  ENTRY(Num1, "1") \
  ENTRY(Num2, "2") \
  ENTRY(Num3, "3") \
  ENTRY(Num4, "4") \
  ENTRY(Num5, "5") \
  ENTRY(Num6, "6") \
  ENTRY(Num7, "7") \
  ENTRY(Num8, "8") \
  ENTRY(Num9, "9") \
  ENTRY(F1, "F1") \
  ENTRY(F2, "F2") \
  ENTRY(F3, "F3") \
  ENTRY(F4, "F4") \
  ENTRY(F5, "F5") \
  ENTRY(F6, "F6") \
  ENTRY(F7, "F7") \
  ENTRY(F8, "F8") \
  ENTRY(F9, "F9") \
  ENTRY(F10, "F10") \
  ENTRY(F11, "F11") \
  ENTRY(F12, "F12") \
  ENTRY(Return, "Enter") \
  ENTRY(Escape, "Esc") \
  ENTRY(Tab, "Tab") \
  ENTRY(Space, "Space") \
  ENTRY(Backspace, "Backspace") \
  ENTRY(Insert, "Insert") \
  ENTRY(Delete, "Delete") \
  ENTRY(Home, "Home") \
  ENTRY(End, "End") \
  ENTRY(PageUp, "Page Up") \
  ENTRY(PageDown, "Page Down") \
  ENTRY(LShift, "Left Shift") \
  ENTRY(RShift, "Right Shift") \
  ENTRY(LCtrl, "Left Ctrl") \
  ENTRY(RCtrl, "Right Ctrl") \
  ENTRY(LAlt, "Left Alt") \
  ENTRY(RAlt, "Right Alt") \
  ENTRY(Minus, "-") \
  ENTRY(Equals, "=") \
  ENTRY(LeftBracket, "[") \
  ENTRY(RightBracket, "]") \
  ENTRY(Backslash, "\\") \
  ENTRY(Semicolon, ";") \
  ENTRY(Apostrophe, "'") \
  ENTRY(Grave, "`") \
  ENTRY(Comma, ",") \
  ENTRY(Period, ".") \
  ENTRY(Slash, "/") \
  ENTRY(Keypad0, "Keypad 0") \
  ENTRY(Keypad1, "Keypad 1") \
  ENTRY(Keypad2, "Keypad 2") \
  ENTRY(Keypad3, "Keypad 3") \
  ENTRY(Keypad4, "Keypad 4") \
  ENTRY(Keypad5, "Keypad 5") \
  ENTRY(Keypad6, "Keypad 6") \
  ENTRY(Keypad7, "Keypad 7") \
  ENTRY(Keypad8, "Keypad 8") \
  ENTRY(Keypad9, "Keypad 9") \
  ENTRY(KeypadEnter, "Keypad Enter") \
  ENTRY(KeypadPlus, "Keypad +") \
  ENTRY(KeypadMinus, "Keypad -") \
  ENTRY(KeypadMultiply, "Keypad *") \
  ENTRY(KeypadDivide, "Keypad /") \
  ENTRY(KeypadPeriod, "Keypad .") \

#define NUKORA_PAD_BUTTONS(ENTRY) \
  ENTRY(Unknown, "Unknown") \
  ENTRY(South, "South (A on Xbox, Cross on PlayStation)") \
  ENTRY(East, "East (B on Xbox, Circle)") \
  ENTRY(West, "West (X on Xbox, Square)") \
  ENTRY(North, "North (Y on Xbox, Triangle)") \
  ENTRY(Back, "Back / Select") \
  ENTRY(Start, "Start") \
  ENTRY(DpadUp, "D-pad Up") \
  ENTRY(DpadDown, "D-pad Down") \
  ENTRY(DpadLeft, "D-pad Left") \
  ENTRY(DpadRight, "D-pad Right") \
  ENTRY(LeftShoulder, "Left Shoulder") \
  ENTRY(RightShoulder, "Right Shoulder") \
  ENTRY(LeftStick, "Left Stick (click)") \
  ENTRY(RightStick, "Right Stick (click)") \

#define NUKORA_ENUMERATOR(name, label) name,
enum class Key { NUKORA_KEYS(NUKORA_ENUMERATOR) Count_ };
enum class PadButton { NUKORA_PAD_BUTTONS(NUKORA_ENUMERATOR) Count_ };
#undef NUKORA_ENUMERATOR

enum class PadAxis { LeftX, LeftY, RightX, RightY, TriggerLeft, TriggerRight, Count_ };

const char* key_id(Key k);              // "RShift"; "Unknown" for anything else
const char* key_label(Key k);           // "Right Shift"
Key key_from_id(const std::string& id);  // Key::Unknown if none
const char* pad_button_id(PadButton b);
const char* pad_button_label(PadButton b);
PadButton pad_button_from_id(const std::string& id);
const char* pad_button_short(PadButton b);  // for small spaces: "South", "LB", "D\u2191"

}  // namespace emu::frontend
