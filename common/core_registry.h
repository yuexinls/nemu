// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The list of console cores a frontend can run, and picking the right one for
// a file. Cores are registered explicitly (see frontend/cores.cpp), never by
// static initializers: a static library would silently drop those.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "common/console.h"

namespace emu {

struct CoreEntry {
  SystemInfo info;
  // How sure the core is that it can run this file: 0 no, 1 by its extension,
  // 2 by a signature in the data.
  std::function<int(const u8* data, size_t size, const std::string& file_name)> probe;
  std::function<std::unique_ptr<Console>()> create;
  // Bytes at the start of a file that are a dump format's header, not the
  // game: skipped when a library identifies a game by hash (so a game is the
  // same game however it was dumped, as game databases count it). Optional.
  std::function<size_t(const u8* data, size_t size)> header_size;
};

class CoreRegistry {
 public:
  void add(CoreEntry entry) { cores_.push_back(std::move(entry)); }
  const std::vector<CoreEntry>& cores() const { return cores_; }
  const CoreEntry* find(const std::string& id) const;

  // The core most sure of the file; ties go to the one registered first.
  // Null (and `error` filled) if none claims it.
  const CoreEntry* detect(const u8* data, size_t size, const std::string& file_name, std::string& error) const;

  // Lowercase extension of a file name, without the dot ("" if none).
  static std::string extension(const std::string& file_name);

 private:
  std::vector<CoreEntry> cores_;
};

}  // namespace emu
