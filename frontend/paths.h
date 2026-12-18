// Copyright (c) 2026 Nukora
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

// Where Nukora keeps its own files (saves, states, screenshots, the library):
// NUKORA_DATA_DIR if set; else %APPDATA%\Nukora on Windows,
// ~/Library/Application Support/Nukora on macOS, $XDG_DATA_HOME/Nukora or
// ~/.local/share/Nukora elsewhere (the same folders as Qt's AppDataLocation for
// an application named "Nukora" with no organization). Empty if none is known.
std::string default_data_dir();

// The project was called Nemu until v0.5.0. If the default data folder does
// not exist yet but the old one (the same place, named "Nemu") does, it is
// moved to the new name, so saves, states, the library, settings and the
// RetroAchievements login carry over. Returns the folder to use: the new one,
// or the old one if it could not be moved (with `note` saying why). Only for
// the default folder: one given by the player is used as it is.
std::string adopt_legacy_data_dir(const std::string& data_dir, std::string& note);

// Portable mode: a file named portable.txt beside the program keeps everything
// in a "data" folder beside it (a USB stick, a folder to carry around). Returns
// that folder, or "" when there is no portable.txt in `program_dir`.
std::string portable_data_dir(const std::string& program_dir);

}  // namespace emu::frontend
