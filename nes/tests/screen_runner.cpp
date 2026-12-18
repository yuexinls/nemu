// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs a ROM headless and prints the text found in nametable 0, for the older
// blargg tests that report on screen (and by beeping) instead of at $6000.
// Console text is stored as ASCII tile indices, so no rendering is needed.
//
// Usage: screen_runner <rom.nes> [--seconds N] [--every S] [--ppm out.ppm] [--expect TEXT]...
// Stops early as soon as the screen shows "passed" or "failed" (any case).
//   --ppm F        write the final complete frame as a binary PPM image
//   --every S      also print the screen every S emulated seconds (default: only at the end)
//   --expect TEXT  for ROMs that print a result code or checksum instead of a verdict:
//                  pass if the screen shows TEXT (exact case). Repeat it for ROMs whose
//                  correct output depends on the console revision; any one passes.
// Exit code: 0 if the final screen contains "passed" (any case) or an expected text,
// 1 otherwise, 2 on usage error.
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "nes/core/nes.h"
#include "nes/tests/screen_text.h"

namespace {

std::string scrape(const emu::nes::Bus& bus) { return test::scrape_screen(bus); }

std::vector<std::string> g_expect;

bool has_expected(const std::string& text) {
  for (const auto& e : g_expect)
    if (text.find(e) != std::string::npos) return true;
  return false;
}

bool has_verdict(const std::string& text) {
  std::string lower = text;
  for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return lower.find("passed") != std::string::npos || lower.find("failed") != std::string::npos ||
         has_expected(text);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <rom.nes> [--seconds N] [--every S]\n", argv[0]);
    return 2;
  }
  double seconds = 20, every = 0;
  const char* ppm = nullptr;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--every") && i + 1 < argc) every = std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--ppm") && i + 1 < argc) ppm = argv[++i];
    else if (!std::strcmp(argv[i], "--expect") && i + 1 < argc) g_expect.emplace_back(argv[++i]);
  }
  std::ifstream f(argv[1], std::ios::binary);
  std::vector<emu::u8> rom((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  emu::nes::Nes nes;
  std::string error;
  if (!nes.load(rom.data(), rom.size(), error)) {
    std::fprintf(stderr, "ROM rejected: %s\n", error.c_str());
    return 2;
  }
  constexpr double kHz = 1789773.0;
  const unsigned long long limit = static_cast<unsigned long long>(seconds * kHz);
  unsigned long long next_print = every > 0 ? static_cast<unsigned long long>(every * kHz) : ~0ull;
  unsigned long long next_check = 450000;
  while (nes.bus().cycles() < limit) {
    for (int i = 0; i < 1000; ++i) nes.cpu().step();
    if (nes.bus().cycles() >= next_check) {  // every ~0.25 emulated seconds
      next_check += 450000;
      if (has_verdict(scrape(nes.bus()))) break;
    }
    if (nes.bus().cycles() >= next_print) {
      std::printf("--- t=%.1fs ---\n%s", nes.bus().cycles() / kHz, scrape(nes.bus()).c_str());
      next_print += static_cast<unsigned long long>(every * kHz);
    }
  }
  if (ppm) {  // finish the frame in progress so the image is complete
    while (nes.bus().ppu().scanline() >= 240 || nes.bus().ppu().scanline() == 0) nes.cpu().step();
    while (nes.bus().ppu().scanline() < 240) nes.cpu().step();
    const emu::VideoFrame v = nes.video();
    std::ofstream out(ppm, std::ios::binary);
    out << "P6\n" << v.width << " " << v.height << "\n255\n";
    for (int i = 0; i < v.width * v.height; ++i) {
      const char rgb[3] = {static_cast<char>(v.pixels[i] >> 16), static_cast<char>(v.pixels[i] >> 8), static_cast<char>(v.pixels[i])};
      out.write(rgb, 3);
    }
  }
  const std::string text = scrape(nes.bus());
  std::printf("%s", text.c_str());
  std::string lower = text;
  for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (lower.find("failed") != std::string::npos) return 1;
  return lower.find("passed") != std::string::npos || has_expected(text) ? 0 : 1;
}
