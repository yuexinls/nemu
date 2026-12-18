// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Cheat codes. Parsed into the two kinds a console can apply:
//  - read patches: the Game Genie's kind, it changes what the CPU reads from
//    the cartridge (Console::set_read_patches; the NES has it);
//  - RAM writes: the Action Replay's kind, a value written into RAM after
//    every frame (through Console::memory_regions: any console).
// Accepted forms (several in one entry, separated by '+', ',' or spaces):
//  - NES Game Genie: 6 or 8 letters of APZLGITYEOXUKSVN ("SXIOPO");
//  - SNES Game Genie: "XXXX-XXXX" (a read patch);
//  - SNES Pro Action Replay: 8 hex digits, 24-bit address then value
//    ("7E0DBF09"): a RAM write in work RAM, else a read patch;
//  - raw "AAAA:VV" (hex, up to 24 bits): a RAM write where the console maps RAM, else a read
//    patch; "AAAA?CC:VV" a read patch only while the byte there is CC.
#include <string>
#include <vector>

#include "common/console.h"

namespace emu::frontend {

struct Cheat {
  enum class Kind { ReadPatch, RamWrite };
  Kind kind = Kind::ReadPatch;
  u32 address = 0;
  u8 value = 0;
  int compare = -1;  // read patches only
  bool operator==(const Cheat&) const = default;
};

// Decodes one Game Genie code (6 or 8 letters, any case) into a read patch.
bool decode_game_genie(const std::string& code, Cheat& out);
bool decode_snes_game_genie(const std::string& code, Cheat& out);

// Parses a cheat entry for a system ("nes"...). `ram` lists the console's
// mapped memory: raw codes inside it become RAM writes. False with `error`
// (for people) if any part is not understood.
bool parse_cheat(const std::string& system_id, const std::string& text, const std::vector<MemoryRegion>& ram,
                 std::vector<Cheat>& out, std::string& error);

}  // namespace emu::frontend
