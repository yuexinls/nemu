// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/core_registry.h"

#include <cctype>

namespace emu {

const CoreEntry* CoreRegistry::find(const std::string& id) const {
  for (const auto& c : cores_)
    if (c.info.id == id) return &c;
  return nullptr;
}

std::string CoreRegistry::extension(const std::string& file_name) {
  const size_t slash = file_name.find_last_of("/\\");
  const size_t dot = file_name.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
  std::string ext = file_name.substr(dot + 1);
  for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return ext;
}

const CoreEntry* CoreRegistry::detect(const u8* data, size_t size, const std::string& file_name,
                                      std::string& error) const {
  const CoreEntry* best = nullptr;
  int best_score = 0;
  for (const auto& c : cores_) {
    const int score = c.probe ? c.probe(data, size, file_name) : 0;
    if (score > best_score) {
      best = &c;
      best_score = score;
    }
  }
  if (!best) {
    std::string known;
    for (const auto& c : cores_)
      for (const auto& e : c.info.extensions) known += (known.empty() ? "." : ", .") + e;
    error = "not a game file Nukora recognizes" + (known.empty() ? std::string() : " (it knows " + known + ")");
  }
  return best;
}

}  // namespace emu
