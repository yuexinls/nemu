// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Cheats and mods: Game Genie decoding (a known code, and round trips through
// an encoder written here), entry parsing, the NES's read hook, RAM cheats and
// mods applied by a Session to a real game.
#include <filesystem>
#include <fstream>

#include "common/patch.h"
#include "common/tests/test_util.h"
#include "frontend/cheats.h"
#include "frontend/session.h"
#include "nes/core/nes.h"

using namespace emu;
using namespace emu::frontend;
namespace fs = std::filesystem;

namespace {

std::string encode_genie(u32 address, u8 value, int compare) {
  static const char* letters = "APZLGITYEOXUKSVN";
  const u32 a = address - 0x8000;
  int n[8] = {};
  n[0] = (value & 7) | ((value >> 4) & 8);
  n[1] = ((value >> 4) & 7) | ((a >> 4) & 8);
  n[2] = ((a >> 4) & 7);
  n[3] = ((a >> 12) & 7) | (a & 8);
  n[4] = (a & 7) | ((a >> 8) & 8);
  n[5] = ((a >> 8) & 7);
  std::string out;
  if (compare < 0) {
    n[5] |= value & 8;
    for (int i = 0; i < 6; ++i) out += letters[n[i]];
  } else {
    n[2] |= 8;  // (the 8-letter flag the hardware reads; decoding ignores it)
    n[5] |= compare & 8;
    n[6] = (compare & 7) | ((compare >> 4) & 8);
    n[7] = ((compare >> 4) & 7) | (value & 8);
    for (int i = 0; i < 8; ++i) out += letters[n[i]];
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  Cheat c;
  CHECK(decode_game_genie("SXIOPO", c));  // Super Mario Bros.: infinite lives
  CHECK(c.address == 0x91D9 && c.value == 0xAD && c.compare == -1 && c.kind == Cheat::Kind::ReadPatch);
  CHECK(decode_game_genie("sxiopo", c) && c.address == 0x91D9);  // any case
  CHECK(!decode_game_genie("SXIOP", c) && !decode_game_genie("SXIOPB", c) && !decode_game_genie("SXIOPOSXI", c));
  unsigned s = 3;
  for (int i = 0; i < 2000; ++i) {
    s = s * 1103515245 + 12345;
    const u32 addr = 0x8000 + ((s >> 8) & 0x7FFF);
    const u8 val = static_cast<u8>(s >> 3), cmp = static_cast<u8>(s >> 20);
    const bool eight = (s >> 30) & 1;
    CHECK(decode_game_genie(encode_genie(addr, val, eight ? cmp : -1), c));
    CHECK(c.address == addr && c.value == val && c.compare == (eight ? cmp : -1));
  }

  const std::vector<MemoryRegion> ram = {{"ram", "RAM", nullptr, 0x800, false, "", true, 0x0000}};
  std::vector<Cheat> out;
  std::string err;
  CHECK(parse_cheat("nes", "SXIOPO + 0075:09, C123?AB:EA", ram, out, err));
  CHECK(out.size() == 3);
  CHECK(out[1] == (Cheat{Cheat::Kind::RamWrite, 0x75, 0x09, -1}));
  CHECK(out[2] == (Cheat{Cheat::Kind::ReadPatch, 0xC123, 0xEA, 0xAB}));
  CHECK(parse_cheat("nes", "9000:01", ram, out, err) && out[0].kind == Cheat::Kind::ReadPatch);  // not RAM: read patch
  CHECK(!parse_cheat("nes", "", ram, out, err) && err == "Type a code");
  CHECK(!parse_cheat("nes", "HELLO", ram, out, err) && err.find("Game Genie") != std::string::npos);
  CHECK(!parse_cheat("nes", "0075:109", ram, out, err));  // value > FF
  CHECK(!parse_cheat("nes", "zz:01", ram, out, err));
  CHECK(!parse_cheat("test", "SXIOPO", ram, out, err));  // Game Genie is NES only
  {  // SNES: Pro Action Replay codes and 24-bit addresses
    const std::vector<MemoryRegion> wram = {{"wram", "Work RAM", nullptr, 0x20000, false, "", true, 0x7E0000}};
    CHECK(parse_cheat("snes", "7E0DBF09 80A123EA 7F0000:42", wram, out, err));
    CHECK(out.size() == 3);
    CHECK(out[0] == (Cheat{Cheat::Kind::RamWrite, 0x7E0DBF, 0x09, -1}));
    CHECK(out[1] == (Cheat{Cheat::Kind::ReadPatch, 0x80A123, 0xEA, -1}));  // ROM: a read patch
    CHECK(out[2] == (Cheat{Cheat::Kind::RamWrite, 0x7F0000, 0x42, -1}));
    // Game Genie: the address's bit groups shuffled (Mesen2 and bsnes describe the same order).
    CHECK(parse_cheat("snes", "C2B5-3D0F dd62-6dad", wram, out, err));
    CHECK(out.size() == 2);
    CHECK(out[0] == (Cheat{Cheat::Kind::ReadPatch, 0x809771, 0xAD, -1}));
    CHECK(out[1] == (Cheat{Cheat::Kind::ReadPatch, 0x0082D3, 0x00, -1}));
    CHECK(!parse_cheat("snes", "DG62-6DAD", wram, out, err) && err.find("Game Genie") != std::string::npos);
    CHECK(!parse_cheat("nes", "7E0DBF09", ram, out, err));  // (PAR is the SNES's)
  }

  if (argc < 2) return test_exit_code("cheats_test");
  // The NES's read hook: reads of $C000 (nestest's first byte) change; compare honoured.
  std::ifstream f(argv[1], std::ios::binary);
  const std::vector<u8> rom((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  {
    nes::Nes n;
    std::string e;
    CHECK(n.load(rom.data(), rom.size(), e));
    const u8 real = n.bus().read(0xC000);
    CHECK(n.set_read_patches({{0xC000, 0x42, -1}}));
    CHECK(n.bus().read(0xC000) == 0x42);
    CHECK(n.set_read_patches({{0xC000, 0x42, real ^ 1}}));  // compare does not match: untouched
    CHECK(n.bus().read(0xC000) == real);
    CHECK(n.set_read_patches({{0xC000, 0x42, real}}));
    CHECK(n.bus().read(0xC000) == 0x42);
    CHECK(n.set_read_patches({}));
    CHECK(n.bus().read(0xC000) == real);
    CHECK(n.set_read_patches({{0x0010, 0x42, -1}}));  // RAM is not the cartridge: no effect
    n.bus().write(0x10, 7);
    CHECK(n.bus().read(0x10) == 7);
  }
  // A Session: RAM cheats hold their value every frame; a new game drops cheats;
  // mods are applied in order at load; a bad mod refuses the load.
  const fs::path dir = fs::temp_directory_path() / "nukora_cheats_test";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const std::string game = (dir / "game.nes").string();
  fs::copy_file(argv[1], game);
  AudioOutput silent;
  nes::Nes con;
  Session session(silent, con, Session::Options{});
  std::string last_error;
  session.on_error = [&](const std::string& m) { last_error = m; };
  CHECK(session.load(game));
  CHECK(parse_cheat("nes", "0010:5A SXIOPO", con.memory_regions(), out, err));
  CHECK(session.set_cheats(out));
  for (int i = 0; i < 3; ++i) {
    con.bus().write(0x10, 0);  // the game changes it...
    session.run_step();
    CHECK(con.bus().ram()[0x10] == 0x5A);  // ... the cheat puts it back
  }
  CHECK(con.bus().read(0x91D9) == 0xAD);
  CHECK(session.load(game));  // reloaded: no cheats until set again
  con.bus().write(0x10, 0);
  session.run_step();
  CHECK(con.bus().ram()[0x10] != 0x5A || con.bus().read(0x91D9) != 0xAD);
  // Mods: an IPS changing $C000's byte in the file (offset 16 past the header), then a second on top.
  auto ips = [](u32 offset, u8 byte) {
    std::vector<u8> p = {'P', 'A', 'T', 'C', 'H', u8(offset >> 16), u8(offset >> 8), u8(offset), 0, 1, byte, 'E', 'O', 'F'};
    return p;
  };
  auto write = [](const fs::path& path, const std::vector<u8>& d) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
  };
  write(dir / "a.ips", ips(16, 0x11));
  write(dir / "b.ips", ips(17, 0x22));
  session.set_load_patches({(dir / "a.ips").string(), (dir / "b.ips").string()});
  CHECK(session.load(game));
  CHECK(con.bus().read(0xC000) == 0x11 && con.bus().read(0xC001) == 0x22);
  session.set_load_patches({(dir / "missing.ips").string()});
  CHECK(!session.load(game) && last_error.find("missing.ips") != std::string::npos);
  CHECK(session.has_game() && con.bus().read(0xC000) == 0x11);  // the running game stays
  session.set_load_patches({});
  CHECK(session.load(game) && con.bus().read(0xC000) == rom[16]);
  fs::remove_all(dir);
  return test_exit_code("cheats_test");
}
