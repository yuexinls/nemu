// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/cheats.h"

#include <cctype>

namespace emu::frontend {

namespace {

int genie_digit(char c) {
  static const char* letters = "APZLGITYEOXUKSVN";
  c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (int i = 0; i < 16; ++i)
    if (letters[i] == c) return i;
  return -1;
}

bool hex(const std::string& s, u32 max, u32& out) {
  if (s.empty() || s.size() > 8) return false;
  out = 0;
  for (char c : s) {
    const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                  : (c >= 'a' && c <= 'f')                    ? c - 'a' + 10
                  : (c >= 'A' && c <= 'F')                    ? c - 'A' + 10
                                                              : -1;
    if (d < 0) return false;
    out = out * 16 + static_cast<u32>(d);
  }
  return out <= max;
}

}  // namespace

bool decode_game_genie(const std::string& code, Cheat& out) {
  if (code.size() != 6 && code.size() != 8) return false;
  int n[8] = {};
  for (size_t i = 0; i < code.size(); ++i)
    if ((n[i] = genie_digit(code[i])) < 0) return false;
  // The letters' bits are shuffled into address, value and compare (nesdev wiki).
  out.kind = Cheat::Kind::ReadPatch;
  out.address = 0x8000u + static_cast<u32>(((n[3] & 7) << 12) | ((n[5] & 7) << 8) | ((n[4] & 8) << 8) |
                                           ((n[2] & 7) << 4) | ((n[1] & 8) << 4) | (n[4] & 7) | (n[3] & 8));
  if (code.size() == 6) {
    out.value = static_cast<u8>(((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[5] & 8));
    out.compare = -1;
  } else {
    out.value = static_cast<u8>(((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[7] & 8));
    out.compare = ((n[7] & 7) << 4) | ((n[6] & 8) << 4) | (n[6] & 7) | (n[5] & 8);
  }
  return true;
}

bool parse_cheat(const std::string& system_id, const std::string& text, const std::vector<MemoryRegion>& ram,
                 std::vector<Cheat>& out, std::string& error) {
  out.clear();
  std::vector<std::string> parts;
  std::string cur;
  for (char c : text + ' ') {
    if (c == '+' || c == ',' || c == ';' || std::isspace(static_cast<unsigned char>(c))) {
      if (!cur.empty()) parts.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (parts.empty()) {
    error = "Type a code";
    return false;
  }
  for (const std::string& p : parts) {
    Cheat c;
    const size_t colon = p.find(':');
    if (colon == std::string::npos) {
      if (system_id == "nes" && decode_game_genie(p, c)) {
        out.push_back(c);
        continue;
      }
      u32 par = 0;
      if (system_id == "snes" && p.size() == 8 && hex(p, 0xFFFFFFFFu, par)) {  // Pro Action Replay: AAAAAAVV
        c.address = par >> 8;
        c.value = static_cast<u8>(par);
        c.kind = Cheat::Kind::ReadPatch;
        for (const MemoryRegion& r : ram)
          if (r.mapped && c.address >= r.address && c.address < r.address + r.size) c.kind = Cheat::Kind::RamWrite;
        out.push_back(c);
        continue;
      }
      error = "'" + p + "' is not a code Nemu knows" +
              (system_id == "nes"    ? " (Game Genie: 6 or 8 letters)"
               : system_id == "snes" ? " (Pro Action Replay: 8 hex digits; SNES Game Genie codes are not supported yet)"
                                     : "");
      return false;
    }
    std::string addr = p.substr(0, colon);
    const std::string val = p.substr(colon + 1);
    const size_t q = addr.find('?');
    u32 a = 0, v = 0, cmp = 0;
    const bool has_compare = q != std::string::npos;
    if (!hex(addr.substr(0, q), 0xFFFFFFu, a) || !hex(val, 0xFF, v) || (has_compare && !hex(addr.substr(q + 1), 0xFF, cmp))) {
      error = "'" + p + "': write it as address:value in hex, like 0075:09";
      return false;
    }
    c.address = a;
    c.value = static_cast<u8>(v);
    c.kind = Cheat::Kind::ReadPatch;
    if (has_compare) {
      c.compare = static_cast<int>(cmp);
    } else {
      for (const MemoryRegion& r : ram)
        if (r.mapped && a >= r.address && a < r.address + r.size) c.kind = Cheat::Kind::RamWrite;
    }
    out.push_back(c);
  }
  return true;
}

}  // namespace emu::frontend
