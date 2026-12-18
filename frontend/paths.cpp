// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/paths.h"

#include <cstdlib>

#ifdef _WIN32
#include <cwchar>
#endif

namespace emu::frontend {

namespace {

std::string env(const char* name) {
#ifdef _WIN32
  // _wgetenv: the value as Unicode, not in the ANSI code page.
  std::wstring wname(name, name + std::char_traits<char>::length(name));
  const wchar_t* v = _wgetenv(wname.c_str());
  return v && *v ? utf8_string(std::filesystem::path(v)) : std::string();
#else
  const char* v = std::getenv(name);
  return v && *v ? std::string(v) : std::string();
#endif
}

}  // namespace

namespace {

std::string data_dir_named(const std::string& name) {
#if defined(_WIN32)
  const std::string base = env("APPDATA");
  return base.empty() ? std::string() : utf8_string(utf8_path(base) / utf8_path(name));
#elif defined(__APPLE__)
  const std::string home = env("HOME");
  return home.empty() ? std::string() : home + "/Library/Application Support/" + name;
#else
  if (std::string x = env("XDG_DATA_HOME"); !x.empty()) return x + "/" + name;
  const std::string home = env("HOME");
  return home.empty() ? std::string() : home + "/.local/share/" + name;
#endif
}

}  // namespace

std::string default_data_dir() {
  if (std::string d = env("NUKORA_DATA_DIR"); !d.empty()) return d;
  if (std::string d = env("NEMU_DATA_DIR"); !d.empty()) return d;  // (the working title's)
  return data_dir_named("Nukora");
}

std::string portable_data_dir(const std::string& program_dir) {
  if (program_dir.empty()) return {};
  std::error_code ec;
  const std::filesystem::path dir = utf8_path(program_dir);
  if (!std::filesystem::is_regular_file(dir / "portable.txt", ec)) return {};
  return utf8_string(dir / "data");
}

std::string adopt_legacy_data_dir(const std::string& data_dir, std::string& note) {
  note.clear();
  if (data_dir.empty() || data_dir != data_dir_named("Nukora")) return data_dir;
  const std::string legacy = data_dir_named("Nemu");
  std::error_code ec;
  if (legacy.empty() || std::filesystem::exists(utf8_path(data_dir), ec) ||
      !std::filesystem::is_directory(utf8_path(legacy), ec))
    return data_dir;
  std::filesystem::rename(utf8_path(legacy), utf8_path(data_dir), ec);
  if (ec) {
    note = "could not rename " + legacy + " to " + data_dir + " (" + ec.message() + "): using it where it is";
    return legacy;
  }
  note = "moved " + legacy + " to " + data_dir + " (the project's new name)";
  return data_dir;
}

}  // namespace emu::frontend
