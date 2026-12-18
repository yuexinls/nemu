// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The data folder: its default place, and the move of a folder made under the
// working title (Nemu) to the new name, so nothing of the player's is lost.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "common/tests/test_util.h"
#include "frontend/paths.h"

using namespace emu;
namespace fs = std::filesystem;

int main() {
  {  // portable mode: only with a portable.txt beside the program
    const fs::path dir = fs::temp_directory_path() / "nukora_portable_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    CHECK(frontend::portable_data_dir(dir.string()).empty());
    CHECK(frontend::portable_data_dir("").empty());
    { std::ofstream(dir / "portable.txt") << ""; }
    CHECK(frontend::portable_data_dir(dir.string()) == (dir / "data").string());
    fs::remove(dir / "portable.txt");
    fs::create_directories(dir / "portable.txt");  // (a folder of that name is not it)
    CHECK(frontend::portable_data_dir(dir.string()).empty());
    fs::remove_all(dir);
  }
#if !defined(_WIN32) && !defined(__APPLE__)
  const fs::path root = fs::temp_directory_path() / "nukora_paths_test";
  fs::remove_all(root);
  fs::create_directories(root);
  setenv("XDG_DATA_HOME", root.c_str(), 1);
  unsetenv("NUKORA_DATA_DIR");
  unsetenv("NEMU_DATA_DIR");
  const std::string dir = frontend::default_data_dir();
  CHECK(dir == (root / "Nukora").string());

  std::string note;
  CHECK(frontend::adopt_legacy_data_dir(dir, note) == dir && note.empty());  // (nothing to move)

  // A data folder from before the rename: moved, contents and all.
  fs::create_directories(root / "Nemu" / "saves" / "snes");
  std::ofstream(root / "Nemu" / "saves" / "snes" / "game.srm") << "save";
  std::ofstream(root / "Nemu" / "settings.ini") << "[ra]\ntoken=x\n";
  CHECK(frontend::adopt_legacy_data_dir(dir, note) == dir);
  CHECK(!note.empty());
  CHECK(fs::exists(root / "Nukora" / "saves" / "snes" / "game.srm"));
  CHECK(fs::exists(root / "Nukora" / "settings.ini"));
  CHECK(!fs::exists(root / "Nemu"));

  // Both exist: the new one is used, the old one left alone.
  fs::create_directories(root / "Nemu");
  CHECK(frontend::adopt_legacy_data_dir(dir, note) == dir && note.empty());
  CHECK(fs::exists(root / "Nemu"));

  // A folder the player chose: used as it is.
  CHECK(frontend::adopt_legacy_data_dir((root / "elsewhere").string(), note) == (root / "elsewhere").string());

  // The old environment variable still works.
  setenv("NEMU_DATA_DIR", (root / "custom").c_str(), 1);
  CHECK(frontend::default_data_dir() == (root / "custom").string());
  setenv("NUKORA_DATA_DIR", (root / "custom2").c_str(), 1);
  CHECK(frontend::default_data_dir() == (root / "custom2").string());
  fs::remove_all(root);
#endif
  return test_exit_code("paths_test");
}
