// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs one of blargg's test ROMs headless and reports its verdict.
//
// Protocol (from blargg's readmes): once $6001-$6003 hold DE B0 61, $6000 is
// the status: $80 running, $81 "press reset in >= 100 ms", $00-$7F finished
// with that result code (0 = pass). Text output starts at $6004, NUL-terminated.
//
// Usage: blargg_runner <rom.nes> [--max-seconds N] [--quiet] [--mmc3-alt]
//   --mmc3-alt  emulate the original MMC3 (rev A) IRQ behaviour
// Exit code: the test's result code (0 = pass); 100 = timed out / never
// started; 2 = usage or load error.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "nes/core/nes.h"

namespace {

constexpr double kCpuHz = 1789773.0;

bool read_file(const char* path, std::vector<emu::u8>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

bool signature_ok(const emu::nes::Bus& bus) {
  return bus.peek(0x6001) == 0xDE && bus.peek(0x6002) == 0xB0 && bus.peek(0x6003) == 0x61;
}

std::string read_text(const emu::nes::Bus& bus) {
  std::string s;
  for (unsigned a = 0x6004; a < 0x8000; ++a) {
    const emu::u8 c = bus.peek(static_cast<emu::u16>(a));
    if (c == 0) break;
    s.push_back(static_cast<char>(c));
  }
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <rom.nes> [--max-seconds N] [--quiet]\n", argv[0]);
    return 2;
  }
  double max_seconds = 300;
  bool quiet = false;
  bool mmc3_alt = false;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--max-seconds") && i + 1 < argc) max_seconds = std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--quiet")) quiet = true;
    else if (!std::strcmp(argv[i], "--mmc3-alt")) mmc3_alt = true;
  }

  std::vector<emu::u8> rom;
  if (!read_file(argv[1], rom)) {
    std::fprintf(stderr, "cannot read %s\n", argv[1]);
    return 2;
  }
  emu::nes::Nes nes;
  nes.mapper_options().mmc3_old_irq = mmc3_alt;
  std::string error;
  if (!nes.load(rom.data(), rom.size(), error)) {
    std::fprintf(stderr, "ROM rejected: %s\n", error.c_str());
    return 2;
  }

  const auto& bus = nes.bus();
  const unsigned long long limit = static_cast<unsigned long long>(max_seconds * kCpuHz);
  constexpr unsigned long long kResetDelay = 200000;  // ~110 ms, > the required 100 ms
  bool reset_scheduled = false, awaiting_rewrite = false;
  unsigned long long reset_at = 0;

  while (bus.cycles() < limit) {
    for (int i = 0; i < 2000; ++i) nes.cpu().step();
    if (!signature_ok(bus)) continue;
    const emu::u8 status = bus.peek(0x6000);

    if (awaiting_rewrite) {  // after a reset, ignore the stale $81 until the ROM rewrites it
      if (status != 0x81) awaiting_rewrite = false;
      continue;
    }
    if (status == 0x81) {
      if (!reset_scheduled) {
        reset_scheduled = true;
        reset_at = bus.cycles() + kResetDelay;
      } else if (bus.cycles() >= reset_at) {
        nes.reset();
        reset_scheduled = false;
        awaiting_rewrite = true;
      }
      continue;
    }
    if (status < 0x80) {
      const std::string text = read_text(bus);
      if (!quiet) std::printf("%s\n", text.c_str());
      std::printf("[%s] result code %02X after %.2f emulated seconds\n",
                  status == 0 ? "PASS" : "FAIL", status, bus.cycles() / kCpuHz);
      return status;
    }
  }

  const bool started = signature_ok(bus);
  if (!quiet && started) std::printf("%s\n", read_text(bus).c_str());
  std::printf("[TIMEOUT] %s; pc=%04X after %.0f emulated seconds\n",
              started ? "test started but never finished" : "no $DE $B0 $61 signature (test never started)",
              nes.cpu().regs().pc, max_seconds);
  return 100;
}
