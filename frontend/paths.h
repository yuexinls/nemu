// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Paths: every path the frontend passes around is a UTF-8 std::string (what
// Qt's toStdString() and SDL's drop events give). These convert it to and
// from std::filesystem::path without going through the system code page, which
// MSVC would otherwise use for a plain std::string (breaking "Jeux vidéo").
#include <filesystem>
#include <string>

namespace emu::frontend {

inline std::filesystem::path utf8_path(const std::string& s) {
  return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

inline std::string utf8_string(const std::filesystem::path& p) {
  const std::u8string u = p.u8string();
  return std::string(u.begin(), u.end());
}

// Where Nemu keeps its own files (saves, states, screenshots, the library):
// NEMU_DATA_DIR if set; else %APPDATA%\Nemu on Windows,
// ~/Library/Application Support/Nemu on macOS, $XDG_DATA_HOME/Nemu or
// ~/.local/share/Nemu elsewhere (the same folders as Qt's AppDataLocation for
// an application named "Nemu" with no organization). Empty if none is known.
std::string default_data_dir();

}  // namespace emu::frontend
