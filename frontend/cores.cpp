// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/cores.h"

#include <cstring>
#include <memory>

#include "nes/core/nes.h"
#include "snes/core/snes_console.h"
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

  CoreEntry snes;
  snes.info = snes::SnesConsole().system();
  snes.probe = [](const u8*, size_t, const std::string& name) {
    const std::string ext = CoreRegistry::extension(name);
    return ext == "sfc" || ext == "smc" ? 1 : 0;  // (SNES files have no signature)
  };
  snes.create = [] { return std::unique_ptr<Console>(new snes::SnesConsole()); };
  // A copier's 512-byte header (No-Intro hashes the game without it).
  snes.header_size = [](const u8*, size_t size) -> size_t { return size % 1024 == 512 ? 512 : 0; };
  registry.add(std::move(snes));

  CoreEntry test;
  test.info = testcore::TestConsole().system();
  test.probe = [](const u8* data, size_t size, const std::string& name) {
    if (size >= 8 && std::memcmp(data, "NUKOTEST", 8) == 0) return 2;
    return CoreRegistry::extension(name) == "ntest" ? 1 : 0;
  };
  test.create = [] { return std::unique_ptr<Console>(new testcore::TestConsole()); };
  registry.add(std::move(test));
}

}  // namespace emu::frontend
