// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/cores.h"

#include <cstring>
#include <memory>

#include "nes/core/nes.h"
#include "testcore/testcore.h"

namespace emu::frontend {

void register_cores(CoreRegistry& registry) {
  CoreEntry nes;
  nes.info = nes::Nes().system();
  nes.probe = [](const u8* data, size_t size, const std::string& name) {
    if (size >= 4 && std::memcmp(data, "NES\x1A", 4) == 0) return 2;  // iNES / NES 2.0 header
    return CoreRegistry::extension(name) == "nes" ? 1 : 0;
  };
  nes.create = [] { return std::unique_ptr<Console>(new nes::Nes()); };
  // The 16-byte iNES / NES 2.0 header (No-Intro hashes the rest, trainer included).
  nes.header_size = [](const u8* data, size_t size) -> size_t {
    return size >= 16 && std::memcmp(data, "NES\x1A", 4) == 0 ? 16 : 0;
  };
  registry.add(std::move(nes));

  CoreEntry test;
  test.info = testcore::TestConsole().system();
  test.probe = [](const u8* data, size_t size, const std::string& name) {
    if (size >= 8 && std::memcmp(data, "NEMUTEST", 8) == 0) return 2;
    return CoreRegistry::extension(name) == "ntest" ? 1 : 0;
  };
  test.create = [] { return std::unique_ptr<Console>(new testcore::TestConsole()); };
  registry.add(std::move(test));
}

}  // namespace emu::frontend
