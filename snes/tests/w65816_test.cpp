// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The 65C816 against Tom Harte's SingleStepTests
// (https://github.com/SingleStepTests/65816, MIT): for each opcode, 10,000
// tests in native and 10,000 in emulation mode (MVN/MVP: 100 each), each one
// instruction from a known state. Checked: every register, the memory, and
// every bus cycle: for cycles that drive the bus (VDA or VPA) the address,
// the value, read or write, and the kind (opcode, operand, data, vector);
// internal cycles must be internal (their address is not compared: the SNES
// does not put internal cycles on its bus).
//
//   w65816_test <folder with the v1/*.json files> [opcode files, e.g. a9.n 54.e] [--verbose]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "snes/core/w65816.h"

using emu::u16;
using emu::u32;
using emu::u8;
using emu::snes::W65816;

namespace {

// ---- just enough JSON for these files ----------------------------------------
class Json {
 public:
  explicit Json(const std::string& text) : p_(text.c_str()), end_(text.c_str() + text.size()) {}
  void ws() {
    while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) ++p_;
  }
  bool peek(char c) {
    ws();
    return p_ < end_ && *p_ == c;
  }
  bool accept(char c) {
    if (!peek(c)) return false;
    ++p_;
    return true;
  }
  void expect(char c) {
    if (!accept(c)) fail(c);
  }
  std::string string() {
    expect('"');
    const char* start = p_;
    while (p_ < end_ && *p_ != '"') ++p_;
    std::string s(start, p_);
    ++p_;
    return s;
  }
  // An integer, or null (-1).
  long long number() {
    ws();
    if (std::strncmp(p_, "null", 4) == 0) {
      p_ += 4;
      return -1;
    }
    char* after = nullptr;
    const long long v = std::strtoll(p_, &after, 10);
    if (after == p_) fail('0');
    p_ = after;
    return v;
  }
  void skip_value() {
    ws();
    if (*p_ == '"') {
      string();
    } else if (accept('[')) {
      if (!accept(']')) {
        do skip_value();
        while (accept(','));
        expect(']');
      }
    } else if (accept('{')) {
      if (!accept('}')) {
        do {
          string();
          expect(':');
          skip_value();
        } while (accept(','));
        expect('}');
      }
    } else {
      number();
    }
  }
  bool done() {
    ws();
    return p_ >= end_;
  }
  [[noreturn]] void fail(char wanted) {
    std::fprintf(stderr, "JSON: expected '%c' near: %.40s\n", wanted, p_);
    std::exit(2);
  }

 private:
  const char* p_;
  const char* end_;
};

struct State {
  long long pc = 0, s = 0, p = 0, a = 0, x = 0, y = 0, dbr = 0, d = 0, pbr = 0, e = 0;
  std::vector<std::pair<u32, u8>> ram;
};
struct BusCycle {
  long long addr = -1, value = -1;
  std::string pins;  // e.g. "dp-remx-"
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
          s.ram.emplace_back(u32(addr), u8(value));
        } while (j.accept(','));
        j.expect(']');
      }
      continue;
    }
    const long long v = j.number();
    if (key == "pc") s.pc = v;
    else if (key == "s") s.s = v;
    else if (key == "p") s.p = v;
    else if (key == "a") s.a = v;
    else if (key == "x") s.x = v;
    else if (key == "y") s.y = v;
    else if (key == "dbr") s.dbr = v;
    else if (key == "d") s.d = v;
    else if (key == "pbr") s.pbr = v;
    else if (key == "e") s.e = v;
  } while (j.accept(','));
  j.expect('}');
  return s;
}

bool parse_test(Json& j, Test& t) {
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
          c.pins = j.string();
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
  return true;
}

// ---- a flat 16 MiB machine that records every cycle --------------------------
struct Recorded {
  enum Kind : u8 { Read, Write, Idle } kind;
  W65816::Cycle cycle;
  u32 addr;
  u8 value;
};

class TestBus final : public W65816::Bus {
 public:
  TestBus() : mem_(1u << 24, 0) {}
  u8 read(u32 addr, W65816::Cycle kind) override {
    const u8 v = mem_[addr];
    log.push_back({Recorded::Read, kind, addr, v});
    return v;
  }
  void write(u32 addr, u8 value) override {
    mem_[addr] = value;
    touched_.push_back(addr);
    log.push_back({Recorded::Write, W65816::Cycle::Data, addr, value});
  }
  void idle() override { log.push_back({Recorded::Idle, W65816::Cycle::Data, 0, 0}); }
  void poke(u32 addr, u8 v) {
    mem_[addr] = v;
    touched_.push_back(addr);
  }
  u8 peek(u32 addr) const { return mem_[addr]; }
  void clear() {
    for (u32 a : touched_) mem_[a] = 0;
    touched_.clear();
    log.clear();
  }
  std::vector<Recorded> log;

 private:
  std::vector<u8> mem_;
  std::vector<u32> touched_;
};

const char* kind_name(W65816::Cycle c) {
  switch (c) {
    case W65816::Cycle::Opcode: return "opcode";
    case W65816::Cycle::Program: return "program";
    case W65816::Cycle::Data: return "data";
    case W65816::Cycle::Vector: return "vector";
  }
  return "?";
}

// What the pins say this cycle is.
bool expected_kind(const std::string& pins, W65816::Cycle& kind) {
  const bool vda = pins[0] == 'd', vpa = pins[1] == 'p', vpb = pins[2] == 'v';
  if (vda && vpa) kind = W65816::Cycle::Opcode;
  else if (vpa) kind = W65816::Cycle::Program;
  else if (vda && vpb) kind = W65816::Cycle::Vector;
  else if (vda) kind = W65816::Cycle::Data;
  else return false;  // internal
  return true;
}

// Runs one test; returns an empty string when it passes, else what differed.
std::string run(const Test& t, TestBus& bus) {
  bus.clear();
  W65816 cpu(bus);  // (fresh: no WAI/STP or interrupt state from the last test)
  for (auto [addr, v] : t.initial.ram) bus.poke(addr, v);
  auto& r = cpu.regs();
  r.pc = u16(t.initial.pc);
  r.s = u16(t.initial.s);
  r.p = u8(t.initial.p);
  r.a = u16(t.initial.a);
  r.x = u16(t.initial.x);
  r.y = u16(t.initial.y);
  r.dbr = u8(t.initial.dbr);
  r.d = u16(t.initial.d);
  r.pbr = u8(t.initial.pbr);
  r.e = t.initial.e != 0;
  cpu.normalize();

  const u8 opcode = bus.peek(u32(t.initial.pbr) << 16 | u32(t.initial.pc));
  // The one place this suite and the hardware differ: (d,x) in emulation mode
  // with DL != 0 when the pointer's first byte is at $xxFF. The suite reads
  // the second byte from the next page; a real 65816 stays in the page
  // (gilyon's cputest, run on hardware, checks it). Such tests are skipped.
  if (t.initial.e && (t.initial.d & 0xFF) && (opcode & 0x1F) == 0x01) {
    const u8 operand = bus.peek(u32(t.initial.pbr) << 16 | u16(t.initial.pc + 1));
    if (((t.initial.d + operand + (t.initial.x & 0xFF)) & 0xFF) == 0xFF) return "skip";
  }
  size_t expected_cycles = 0;
  for (const BusCycle& c : t.cycles)
    if (c.addr >= 0 || c.pins != "--------") ++expected_cycles;
  cpu.step();
  if (opcode == 0x44 || opcode == 0x54) {  // a block move: one test is the whole move
    while (r.pc == u16(t.initial.pc) && r.pbr == u8(t.initial.pbr) && bus.log.size() < expected_cycles + 16) cpu.step();
  }

  char buf[256];
  std::string out;
  auto differ = [&](const char* what, long long ours, long long theirs) {
    if (ours == theirs) return;
    std::snprintf(buf, sizeof buf, "  %s: %llX, expected %llX\n", what, ours, theirs);
    out += buf;
  };
  differ("pc", r.pc, t.final.pc);
  differ("s", r.s, t.final.s);
  differ("p", r.p, t.final.p);
  differ("a", r.a, t.final.a);
  differ("x", r.x, t.final.x);
  differ("y", r.y, t.final.y);
  differ("dbr", r.dbr, t.final.dbr);
  differ("d", r.d, t.final.d);
  differ("pbr", r.pbr, t.final.pbr);
  differ("e", r.e, t.final.e);
  for (auto [addr, v] : t.final.ram) {
    if (bus.peek(addr) != v) {
      std::snprintf(buf, sizeof buf, "  ram[%06X]: %02X, expected %02X\n", addr, bus.peek(addr), v);
      out += buf;
    }
  }

  // Cycles.
  bool cycles_ok = bus.log.size() == expected_cycles;
  for (size_t i = 0; cycles_ok && i < expected_cycles; ++i) {
    const BusCycle& c = t.cycles[i];
    const Recorded& ours = bus.log[i];
    W65816::Cycle kind;
    if (!expected_kind(c.pins, kind)) {
      cycles_ok = ours.kind == Recorded::Idle;
      continue;
    }
    const bool write = c.pins[3] == 'w';
    cycles_ok = ours.kind == (write ? Recorded::Write : Recorded::Read) && ours.addr == u32(c.addr) &&
                (c.value < 0 || ours.value == u8(c.value)) && (write || ours.cycle == kind);
  }
  if (!cycles_ok) {
    out += "  cycles (ours | expected):\n";
    const size_t n = std::max(bus.log.size(), t.cycles.size());
    for (size_t i = 0; i < n; ++i) {
      std::string left = "-", right = "-";
      if (i < bus.log.size()) {
        const Recorded& o = bus.log[i];
        if (o.kind == Recorded::Idle) {
          left = "idle";
        } else {
          std::snprintf(buf, sizeof buf, "%s %06X %02X %s", o.kind == Recorded::Read ? "r" : "w", o.addr, o.value,
                        o.kind == Recorded::Read ? kind_name(o.cycle) : "");
          left = buf;
        }
      }
      if (i < t.cycles.size()) {
        const BusCycle& c = t.cycles[i];
        std::snprintf(buf, sizeof buf, "%06llX %3lld %s", c.addr < 0 ? 0 : c.addr, c.value, c.pins.c_str());
        right = buf;
      }
      std::snprintf(buf, sizeof buf, "    %-26s | %s\n", left.c_str(), right.c_str());
      out += buf;
      if (i > 40) {
        out += "    ...\n";
        break;
      }
    }
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <SingleStepTests 65816 v1 folder> [files like a9.n] [--verbose]\n", argv[0]);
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
    for (int op = 0; op < 256; ++op)
      for (const char* mode : {"n", "e"}) {
        char name[16];
        std::snprintf(name, sizeof name, "%02x.%s", op, mode);
        names.push_back(name);
      }
  }

  TestBus bus;
  long long total = 0, passed = 0, skipped = 0;
  int files_failed = 0, files_missing = 0;
  const auto start = std::chrono::steady_clock::now();
  for (const std::string& name : names) {
    const std::filesystem::path path = dir / (name + ".json");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      ++files_missing;
      if (verbose) std::fprintf(stderr, "%s: missing\n", name.c_str());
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
        const std::string diff = run(t, bus);
        if (diff == "skip") {
          --n;
          ++skipped;
        } else if (diff.empty()) {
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
  std::printf("65816: %lld/%lld tests passed (%zu files, %d with failures, %d missing) in %.1f s;"
              " %lld skipped where the suite differs from hardware ((d,x) in emulation mode, see run())\n",
              passed, total, names.size(), files_failed, files_missing, secs, skipped);
  if (files_missing == static_cast<int>(names.size())) {
    std::printf("no test files found in %s\n", dir.string().c_str());
    return 2;
  }
  CHECK(passed == total);
  CHECK(files_missing == 0);
  return test_exit_code("w65816_test");
}
