// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Determinism, core by core: every game given is run three times from
// power-on with the same pseudo-random input, and the whole console state
// (its save state) compared every 60 frames:
//   A and B straight through: identical (nothing depends on the host);
//   C saved half-way, loaded into a fresh console, and run on: identical to
//   A from there (the save state holds everything that matters).
// This is what input recordings (and fair races) rest on.
//
//   determinism_test [--firmware DIR] [--frames N] game ...
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "common/core_registry.h"
#include "common/patch.h"
#include "common/tests/test_util.h"
#include "frontend/cores.h"
#include "testcore/testcore.h"

using namespace emu;

// Every allocation here starts filled with a different byte, as memory on
// another machine would hold different leftovers: a byte of a console that is
// never written (padding inside a struct saved whole) then differs between the
// runs instead of happening to be 0 in both.
namespace {
unsigned char g_fill = 0x5A;
}

void* operator new(std::size_t n) {
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  g_fill = static_cast<unsigned char>(g_fill * 5 + 0x3B);
  std::memset(p, g_fill | 1, n);
  return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

u32 state_crc(Console& c) {
  std::vector<u8> s;
  c.save_state(s);
  return crc32(s.data(), s.size());
}

struct Run {
  std::vector<u32> crcs;  // every 60 frames
  std::vector<u8> half;   // the state half-way
};

std::unique_ptr<Console> boot(const CoreRegistry& reg, const std::vector<u8>& rom, const std::string& name,
                              const std::string& fw, std::string& err) {
  const CoreEntry* e = reg.detect(rom.data(), rom.size(), name, err);
  if (!e) return nullptr;
  auto c = e->create();
  c->set_firmware_dir(fw);
  c->set_clock_time(946728000);  // (a cartridge clock: fixed, as recordings have it)
  if (!c->load(rom.data(), rom.size(), err)) return nullptr;
  return c;
}

void play(Console& c, int from, int to, Run& run, bool keep_half) {
  const auto ports = c.ports();
  for (int f = from; f < to; ++f) {
    for (size_t p = 0; p < ports.size() && p < 2; ++p) {
      InputState s{};
      u32 x = u32(f) * 2654435761u ^ u32(p) * 40503u;  // pseudo-random, the same every run
      for (int i = 0; i < 12; ++i) {
        x = x * 1103515245u + 12345u;
        s.values[size_t(i)] = s16((x >> 16) % 5 == 0);  // (a fifth of the buttons down)
      }
      c.set_input(int(p), s);
    }
    c.run_frame();
    if ((f + 1) % 60 == 0) run.crcs.push_back(state_crc(c));
    if (keep_half && f + 1 == to) c.save_state(run.half);
  }
}

}  // namespace

int main(int argc, char** argv) {
  CoreRegistry reg;
  frontend::register_cores(reg);
  std::string fw;
  int frames = 600;
  std::vector<std::string> games;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--firmware") && i + 1 < argc) fw = argv[++i];
    else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) frames = std::atoi(argv[++i]);
    else games.push_back(argv[i]);
  }
  // Always: the test console.
  std::vector<std::pair<std::string, std::vector<u8>>> roms = {
      {"test.ntest", {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T', 1, 0, 0, 0, 0, 0, 0, 0, 7}}};
  for (const std::string& g : games) {
    std::ifstream f(g, std::ios::binary);
    roms.emplace_back(g, std::vector<u8>{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()});
  }
  for (const auto& [name, rom] : roms) {
    std::string err;
    auto a = boot(reg, rom, name, fw, err);
    auto b = boot(reg, rom, name, fw, err);
    CHECK(a && b);
    if (!a || !b) {
      std::printf("%s: %s\n", name.c_str(), err.c_str());
      continue;
    }
    Run ra, rb, rc;
    const int half = frames / 2 / 60 * 60;
    play(*a, 0, half, ra, true);
    play(*a, half, frames, ra, false);
    play(*b, 0, frames, rb, false);
    // C: from A's half-way state, in a console of its own.
    auto c = boot(reg, rom, name, fw, err);
    CHECK(c && c->load_state(ra.half));
    if (c) play(*c, half, frames, rc, false);
    const bool same_ab = ra.crcs == rb.crcs;
    const bool same_ac = rc.crcs.size() == ra.crcs.size() - size_t(half / 60) &&
                         std::equal(rc.crcs.begin(), rc.crcs.end(), ra.crcs.begin() + half / 60);
    CHECK(same_ab);
    CHECK(same_ac);
    // (and the state does change: a frozen console would pass trivially)
    CHECK(ra.crcs.size() > 2 && ra.crcs.front() != ra.crcs.back());
    std::printf("%s: %d frames, %s; from a state at %d: %s\n", name.c_str(), frames, same_ab ? "twice identical" : "DIFFERENT",
                half, same_ac ? "identical" : "DIFFERENT");
  }
  return test_exit_code("determinism_test");
}
