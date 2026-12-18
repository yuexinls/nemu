// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs one of Damian Yerrick's Holy Mapperel ROMs and checks its on-screen report
// against what the ROM's file name says the cartridge should be.
//
// File names encode the board: M<mapper>_P<prg>K[_C<chr rom>K|_CR<chr ram>K][_S<save ram>K|_W<work ram>K][_V|_H|...]
// A passing ROM shows, for example:
//     001 SKROM (MMC1)          <- mapper number
//     128K PRG ROM              <- size from the name
//     8K PRG RAM OK             <- "PRG RAM MISSING" when the name has no _S/_W part
//     128K CHR ROM OK           <- ROM or RAM as in the name, always "OK"
//     DETAILED TEST RESULT: 0000
//
// Usage: holymapperel_runner <rom.nes> [--max-seconds N] [--quiet]
// Exit code: 0 pass, 1 fail, 2 usage/load error.
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include "nes/core/nes.h"
#include "nes/tests/screen_text.h"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <rom.nes> [--max-seconds N] [--quiet]\n", argv[0]);
    return 2;
  }
  double max_seconds = 40;
  bool quiet = false;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--max-seconds") && i + 1 < argc) max_seconds = std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--quiet")) quiet = true;
  }

  const std::string path = argv[1];
  const std::string name = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
  std::smatch m;
  if (!std::regex_search(name, m, std::regex("^M(\\d+)(\\.\\d+)?_P(\\d+)K(_C(\\d+)K|_CR(\\d+)K)?(_S(\\d+)K|_W(\\d+)K)?"))) {
    std::fprintf(stderr, "file name does not look like a Holy Mapperel ROM: %s\n", name.c_str());
    return 2;
  }
  const int mapper = std::atoi(m[1].str().c_str());
  const std::string prg_k = m[3].str();
  const bool chr_rom = m[5].matched, chr_ram = m[6].matched;
  const bool has_ram = m[8].matched || m[9].matched;

  std::ifstream f(path, std::ios::binary);
  std::vector<emu::u8> rom((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  emu::nes::Nes nes;
  std::string error;
  if (!nes.load(rom.data(), rom.size(), error)) {
    std::printf("[FAIL] %s: %s\n", name.c_str(), error.c_str());
    return 1;  // an unsupported mapper is a test failure, not a usage error
  }

  // Run until the report has appeared and stopped changing for a while.
  constexpr double kHz = 1789773.0;
  std::string text, last;
  unsigned long long stable_since = 0;
  while (nes.bus().cycles() < static_cast<unsigned long long>(max_seconds * kHz)) {
    for (int i = 0; i < 3000; ++i) nes.cpu().step();
    text = test::scrape_screen(nes.bus());
    if (text != last) {
      last = text;
      stable_since = nes.bus().cycles();
    } else if (text.find("DETAILED TEST RESULT") != std::string::npos && nes.bus().cycles() - stable_since > kHz) {
      break;
    }
  }

  std::vector<std::string> problems;
  auto expect = [&](bool ok, const std::string& what) {
    if (!ok) problems.push_back(what);
  };
  auto has = [&](const std::string& s) { return text.find(s) != std::string::npos; };

  char mapper_str[16];
  std::snprintf(mapper_str, sizeof mapper_str, "%03d ", mapper);
  expect(text.rfind(mapper_str, text.find_first_not_of(" \n")) != std::string::npos ||
             text.find(std::string("\n  ") + mapper_str) != std::string::npos || text.compare(0, 4, mapper_str) == 0 ||
             has(std::string(" ") + mapper_str),
         std::string("mapper line should start with ") + mapper_str);
  expect(has(prg_k + "K PRG ROM"), prg_k + "K PRG ROM");
  expect(has(has_ram ? "PRG RAM OK" : "PRG RAM MISSING"), has_ram ? "PRG RAM OK" : "PRG RAM MISSING");
  expect(has(chr_rom ? "CHR ROM OK" : "CHR RAM OK"), chr_rom ? "CHR ROM OK" : "CHR RAM OK");
  (void)chr_ram;
  expect(has("DETAILED TEST RESULT: 0000"), "DETAILED TEST RESULT: 0000");

  if (!quiet) std::printf("%s\n", text.c_str());
  if (problems.empty()) {
    std::printf("[PASS] %s\n", name.c_str());
    return 0;
  }
  std::printf("[FAIL] %s: missing", name.c_str());
  for (const auto& p : problems) std::printf(" \"%s\";", p.c_str());
  std::printf("\n");
  return 1;
}
