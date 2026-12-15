// Copyright (c) 2026 Nemu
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

std::string default_data_dir() {
  if (std::string d = env("NEMU_DATA_DIR"); !d.empty()) return d;
#if defined(_WIN32)
  const std::string base = env("APPDATA");
  return base.empty() ? std::string() : utf8_string(utf8_path(base) / "Nemu");
#elif defined(__APPLE__)
  const std::string home = env("HOME");
  return home.empty() ? std::string() : home + "/Library/Application Support/Nemu";
#else
  if (std::string x = env("XDG_DATA_HOME"); !x.empty()) return x + "/Nemu";
  const std::string home = env("HOME");
  return home.empty() ? std::string() : home + "/.local/share/Nemu";
#endif
}

}  // namespace emu::frontend
