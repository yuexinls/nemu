// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SPC700 against SingleStepTests' spc700 suite
// (https://github.com/SingleStepTests/spc700, MIT): 1000 tests per opcode,
// each one instruction from a known state. Checked: the registers, the
// memory, and every cycle: read, write or wait, with its address and value
// (dummy reads too: on the S-SMP they can have effects).
//
//   spc700_test <folder with the v1/*.json files> [opcodes like e8 9e] [--verbose]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/spc700.h"
#include "snes/tests/sst_json.h"

using emu::u16;
using emu::u8;
using emu::snes::Spc700;
using sst::Json;

namespace {

struct State {
  long long pc = 0, a = 0, x = 0, y = 0, sp = 0, psw = 0;
  std::vector<std::pair<u16, u8>> ram;
};
struct BusCycle {
  long long addr = -1, value = -1;
  std::string kind;  // "read", "write", "wait"
};
struct Test {
  std::string name;
  State initial, final;
  std::vector<BusCycle> cycles;
};

State parse_state(Json& j) {
  State s;
  j.expect('{');
  do {
    const std::string key = j.string();
    j.expect(':');
    if (key == "ram") {
      j.expect('[');
      if (!j.accept(']')) {
        do {
          j.expect('[');
          const long long addr = j.number();
          j.expect(',');
          const long long value = j.number();
          j.expect(']');
          s.ram.emplace_back(u16(addr), u8(value));
        } while (j.accept(','));
        j.expect(']');
      }
      continue;
    }
    const long long v = j.number();
    if (key == "pc") s.pc = v;
    else if (key == "a") s.a = v;
    else if (key == "x") s.x = v;
    else if (key == "y") s.y = v;
    else if (key == "sp") s.sp = v;
    else if (key == "psw") s.psw = v;
  } while (j.accept(','));
  j.expect('}');
  return s;
}

void parse_test(Json& j, Test& t) {
  t = Test{};
  j.expect('{');
  do {
    const std::string key = j.string();
    j.expect(':');
    if (key == "name") {
      t.name = j.string();
    } else if (key == "initial") {
      t.initial = parse_state(j);
    } else if (key == "final") {
      t.final = parse_state(j);
    } else if (key == "cycles") {
      j.expect('[');
      if (!j.accept(']')) {
        do {
          BusCycle c;
          j.expect('[');
          c.addr = j.number();
          j.expect(',');
          c.value = j.number();
          j.expect(',');
          c.kind = j.string();
          j.expect(']');
          t.cycles.push_back(std::move(c));
        } while (j.accept(','));
        j.expect(']');
      }
    } else {
      j.skip_value();
    }
  } while (j.accept(','));
  j.expect('}');
}

struct Recorded {
  enum Kind : u8 { Read, Write, Wait } kind;
  u16 addr;
  u8 value;
};

class TestBus final : public Spc700::Bus {
 public:
  TestBus() : mem(0x10000, 0) {}
  u8 read(u16 addr) override {
    log.push_back({Recorded::Read, addr, mem[addr]});
    return mem[addr];
  }
  void write(u16 addr, u8 value) override {
    mem[addr] = value;
    log.push_back({Recorded::Write, addr, value});
  }
  void idle() override { log.push_back({Recorded::Wait, 0, 0}); }
  std::vector<u8> mem;
  std::vector<Recorded> log;
};

std::string run(const Test& t) {
  TestBus bus;
  for (auto [addr, v] : t.initial.ram) bus.mem[addr] = v;
  Spc700 cpu(bus);
  auto& r = cpu.regs();
  r.pc = u16(t.initial.pc);
  r.a = u8(t.initial.a);
  r.x = u8(t.initial.x);
  r.y = u8(t.initial.y);
  r.sp = u8(t.initial.sp);
  r.psw = u8(t.initial.psw);
  do cpu.step();
  while (bus.log.size() < t.cycles.size());  // (SLEEP/STOP: the test lists a few halted cycles)

  char buf[160];
  std::string out;
  auto differ = [&](const char* what, long long ours, long long theirs) {
    if (ours == theirs) return;
    std::snprintf(buf, sizeof buf, "  %s: %llX, expected %llX\n", what, ours, theirs);
    out += buf;
  };
  differ("pc", r.pc, t.final.pc);
  differ("a", r.a, t.final.a);
  differ("x", r.x, t.final.x);
  differ("y", r.y, t.final.y);
  differ("sp", r.sp, t.final.sp);
  differ("psw", r.psw, t.final.psw);
  for (auto [addr, v] : t.final.ram) {
    if (bus.mem[addr] != v) {
      std::snprintf(buf, sizeof buf, "  ram[%04X]: %02X, expected %02X\n", addr, bus.mem[addr], v);
      out += buf;
    }
  }
  bool ok = bus.log.size() == t.cycles.size();
  for (size_t i = 0; ok && i < t.cycles.size(); ++i) {
    const BusCycle& c = t.cycles[i];
    const Recorded& o = bus.log[i];
    if (c.kind == "wait") {
      ok = o.kind == Recorded::Wait;
    } else {
      ok = o.kind == (c.kind == "write" ? Recorded::Write : Recorded::Read) && o.addr == u16(c.addr) &&
           (c.value < 0 || o.value == u8(c.value));
    }
  }
  if (!ok) {
    out += "  cycles (ours | expected):\n";
    for (size_t i = 0; i < std::max(bus.log.size(), t.cycles.size()); ++i) {
      std::string left = "-", right = "-";
      if (i < bus.log.size()) {
        const Recorded& o = bus.log[i];
        if (o.kind == Recorded::Wait) left = "wait";
        else {
          std::snprintf(buf, sizeof buf, "%s %04X %02X", o.kind == Recorded::Read ? "read " : "write", o.addr, o.value);
          left = buf;
        }
      }
      if (i < t.cycles.size()) {
        const BusCycle& c = t.cycles[i];
        if (c.kind == "wait") right = "wait";
        else {
          std::snprintf(buf, sizeof buf, "%-5s %04llX %3lld", c.kind.c_str(), c.addr, c.value);
          right = buf;
        }
      }
      std::snprintf(buf, sizeof buf, "    %-18s | %s\n", left.c_str(), right.c_str());
      out += buf;
    }
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <SingleStepTests spc700 v1 folder> [opcodes like e8] [--verbose]\n", argv[0]);
    return 2;
  }
  const std::filesystem::path dir = argv[1];
  bool verbose = false;
  std::vector<std::string> names;
  for (int i = 2; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verbose") == 0) verbose = true;
    else names.push_back(argv[i]);
  }
  if (names.empty()) {
    for (int op = 0; op < 256; ++op) {
      char name[8];
      std::snprintf(name, sizeof name, "%02x", op);
      names.push_back(name);
    }
  }
  long long total = 0, passed = 0;
  int files_failed = 0, files_missing = 0;
  const auto start = std::chrono::steady_clock::now();
  for (const std::string& name : names) {
    std::ifstream in(dir / (name + ".json"), std::ios::binary);
    if (!in) {
      ++files_missing;
      continue;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Json j(text);
    j.expect('[');
    int n = 0, ok = 0, shown = 0;
    Test t;
    if (!j.accept(']')) {
      do {
        parse_test(j, t);
        ++n;
        const std::string diff = run(t);
        if (diff.empty()) {
          ++ok;
        } else if (shown < (verbose ? 3 : 1)) {
          ++shown;
          std::fprintf(stderr, "%s: test \"%s\" failed:\n%s", name.c_str(), t.name.c_str(), diff.c_str());
        }
      } while (j.accept(','));
      j.expect(']');
    }
    total += n;
    passed += ok;
    if (ok != n) {
      ++files_failed;
      std::fprintf(stderr, "%s: %d/%d passed\n", name.c_str(), ok, n);
    }
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::printf("spc700: %lld/%lld tests passed (%zu files, %d with failures, %d missing) in %.1f s\n", passed, total,
              names.size(), files_failed, files_missing, secs);
  if (files_missing == static_cast<int>(names.size())) return 2;
  CHECK(passed == total);
  CHECK(files_missing == 0);
  return test_exit_code("spc700_test");
}
