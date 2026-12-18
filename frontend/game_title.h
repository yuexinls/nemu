// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Display titles from file names, as game collections name their files
// (No-Intro, GoodTools): "Legend of Zelda, The (USA) (Rev 1)" becomes the
// title "The Legend of Zelda" with the tags "USA" and "Rev 1".
#include <string>
#include <vector>

namespace emu::frontend {

struct GameTitle {
  std::string title;              // for people; never empty for a non-empty stem
  std::vector<std::string> tags;  // the (...) and [...] groups, in order, without brackets
};

// `stem`: the file name without folder and extension.
GameTitle clean_title(const std::string& stem);

}  // namespace emu::frontend
