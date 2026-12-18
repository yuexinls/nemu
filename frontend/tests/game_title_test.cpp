// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <string>

#include "common/tests/test_util.h"
#include "frontend/game_title.h"

using emu::frontend::clean_title;
using emu::frontend::GameTitle;

namespace {
bool is(const GameTitle& t, const std::string& title, std::initializer_list<const char*> tags) {
  if (t.title != title || t.tags.size() != tags.size()) {
    std::fprintf(stderr, "  got '%s' with %zu tags\n", t.title.c_str(), t.tags.size());
    return false;
  }
  size_t i = 0;
  for (const char* tag : tags)
    if (t.tags[i++] != tag) return false;
  return true;
}
}  // namespace

int main() {
  CHECK(is(clean_title("Legend of Zelda, The (USA) (Rev 1)"), "The Legend of Zelda", {"USA", "Rev 1"}));
  CHECK(is(clean_title("Super Mario Bros. (World)"), "Super Mario Bros.", {"World"}));
  CHECK(is(clean_title("Legend of Zelda, The - A Link to the Past (USA)"), "The Legend of Zelda - A Link to the Past", {"USA"}));
  CHECK(is(clean_title("Adventures of Lolo (USA) [!]"), "Adventures of Lolo", {"USA", "!"}));
  CHECK(is(clean_title("Castlevania (Europe) (Beta) [T+Fre]"), "Castlevania", {"Europe", "Beta", "T+Fre"}));
  CHECK(is(clean_title("Mega Man 2 (USA, Europe)"), "Mega Man 2", {"USA, Europe"}));
  CHECK(is(clean_title("super_mario_bros"), "super mario bros", {}));
  CHECK(is(clean_title("Snake_Rattle (USA)"), "Snake_Rattle", {"USA"}));         // one word: kept as is
  CHECK(is(clean_title("Tetris"), "Tetris", {}));
  CHECK(is(clean_title("Theme Park"), "Theme Park", {}));                       // no ", The": untouched
  CHECK(is(clean_title("Schtroumpfs, Les (France)"), "Les Schtroumpfs", {"France"}));
  CHECK(is(clean_title("Tom & Jerry ()"), "Tom & Jerry", {}));                  // empty groups dropped
  CHECK(is(clean_title("(USA)"), "(USA)", {"USA"}));                            // nothing left: the file name
  CHECK(is(clean_title("Unclosed (USA"), "Unclosed (USA", {}));
  CHECK(is(clean_title("  Spaced   Out  (J) "), "Spaced Out", {"J"}));
  CHECK(is(clean_title("Final Fantasy (Japan) (Rev A) (Virtual Console)"), "Final Fantasy", {"Japan", "Rev A", "Virtual Console"}));
  return test_exit_code("game_title_test");
}
