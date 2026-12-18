// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs nestest.nes in "automation" mode (PC forced to $C000) and compares the
// CPU trace, line for line, against the reference nestest.log.
//
// Usage: nestest_runner <nestest.nes> <nestest.log> [--dump our_trace.log]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "nes/core/nes.h"
#include "nes/core/trace.h"

namespace {

bool read_file(const char* path, std::vector<emu::u8>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

std::string strip_eol(std::string s) {
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <nestest.nes> <nestest.log> [--dump out.log]\n", argv[0]);
    return 2;
  }
  const char* dump_path = (argc >= 5 && std::strcmp(argv[3], "--dump") == 0) ? argv[4] : nullptr;

  std::vector<emu::u8> rom;
  if (!read_file(argv[1], rom)) {
    std::fprintf(stderr, "cannot read ROM: %s\n", argv[1]);
    return 2;
  }
  std::ifstream log(argv[2]);
  if (!log) {
    std::fprintf(stderr, "cannot read log: %s\n", argv[2]);
    return 2;
  }

  emu::nes::Nes nes;
  std::string error;
  if (!nes.load(rom.data(), rom.size(), error)) {
    std::fprintf(stderr, "ROM rejected: %s\n", error.c_str());
    return 2;
  }
  nes.cpu().regs().pc = 0xC000;  // automation entry point; skips the menu

  std::ofstream dump;
  if (dump_path) dump.open(dump_path);

  std::vector<std::string> history;  // our last few lines, for context on failure
  std::string expected;
  size_t line_no = 0;
  while (std::getline(log, expected)) {
    ++line_no;
    expected = strip_eol(expected);
    const std::string actual = emu::nes::format_trace_line(nes.cpu(), nes.bus());
    if (dump.is_open()) dump << actual << "\n";

    if (actual != expected) {
      std::printf("MISMATCH at log line %zu\n", line_no);
      for (const auto& h : history) std::printf("  ok        %s\n", h.c_str());
      std::printf("  expected  %s\n  actual    %s\n", expected.c_str(), actual.c_str());
      size_t col = 0;
      while (col < expected.size() && col < actual.size() && expected[col] == actual[col]) ++col;
      std::printf("  first difference at column %zu\n", col);
      return 1;
    }
    history.push_back(actual);
    if (history.size() > 4) history.erase(history.begin());

    nes.cpu().step();
  }

  // nestest stores its verdict in $02 (official opcodes) and $03 (unofficial).
  const unsigned official = nes.bus().peek(0x0002);
  const unsigned unofficial = nes.bus().peek(0x0003);
  std::printf("%zu trace lines match.  $02=%02X $03=%02X\n", line_no, official, unofficial);
  if (official != 0 || unofficial != 0) {
    std::printf("FAIL: nestest reports an error code (00 means pass)\n");
    return 1;
  }
  std::printf("PASS\n");
  return 0;
}
