// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/game_title.h"

#include <array>

namespace emu::frontend {

namespace {

std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(' ');
  if (a == std::string::npos) return {};
  return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

std::string collapse_spaces(const std::string& s) {
  std::string out;
  for (char c : s)
    if (c != ' ' || (!out.empty() && out.back() != ' ')) out += c;
  return trim(out);
}

// "Legend of Zelda, The" -> "The Legend of Zelda" (sorted-list names put the
// article last). Only a few languages' articles, and only at the very end.
std::string front_article(const std::string& part) {
  static const std::array<const char*, 13> articles = {"The", "A", "An", "Die", "Der", "Das", "Le",
                                                       "La",  "Les", "El", "Los", "Las", "Il"};
  for (const char* a : articles) {
    const std::string suffix = std::string(", ") + a;
    if (part.size() > suffix.size() && part.compare(part.size() - suffix.size(), suffix.size(), suffix) == 0)
      return std::string(a) + " " + part.substr(0, part.size() - suffix.size());
  }
  return part;
}

}  // namespace

GameTitle clean_title(const std::string& stem) {
  GameTitle out;
  std::string rest;
  for (size_t i = 0; i < stem.size();) {
    const char open = stem[i];
    const char close = open == '(' ? ')' : open == '[' ? ']' : 0;
    const size_t end = close ? stem.find(close, i + 1) : std::string::npos;
    if (end != std::string::npos) {
      if (std::string tag = trim(stem.substr(i + 1, end - i - 1)); !tag.empty()) out.tags.push_back(tag);
      rest += ' ';
      i = end + 1;
    } else {
      rest += stem[i++];
    }
  }
  if (rest.find(' ') == std::string::npos)  // "super_mario_bros": underscores as spaces
    for (char& c : rest)
      if (c == '_') c = ' ';
  rest = collapse_spaces(rest);
  // The article moves within the main title only: "Legend of Zelda, The - A Link to the Past".
  const size_t dash = rest.find(" - ");
  out.title = dash == std::string::npos ? front_article(rest) : front_article(rest.substr(0, dash)) + rest.substr(dash);
  if (out.title.empty()) out.title = stem;
  return out;
}

}  // namespace emu::frontend
