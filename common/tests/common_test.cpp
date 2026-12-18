// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Save-state file header and core registry.
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "common/core_registry.h"
#include "common/state_file.h"
#include "common/tests/test_util.h"

using namespace emu;

int main(int, char**) {
  // --- state files: round trip, thumbnail from the display size, damage ---
  {
    std::vector<u32> px(512 * 240);
    for (int y = 0; y < 240; ++y)
      for (int x = 0; x < 512; ++x) px[static_cast<size_t>(y * 512 + x)] = (x < 256) ? 0xFF0000u : 0x0000FFu;
    VideoFrame f{px.data(), 512, 240, 512, 256, 240};  // double-width pixels, shown 256 wide
    const std::vector<u8> payload = {1, 2, 3, 4, 5};
    const auto file = write_state_file("nes", 1700000000, f, payload);
    StateHeader h;
    std::vector<u8> out;
    std::string err;
    CHECK(read_state_file(file, h, out, err));
    CHECK(h.system_id == "nes");
    CHECK_EQ(h.unix_time, 1700000000u);
    CHECK_EQ(h.thumb_w, 128);  // fits 128 x 128, keeping the 256:240 display shape
    CHECK_EQ(h.thumb_h, 120);
    CHECK_EQ(h.thumb_rgb.size(), 128u * 120u * 3u);
    CHECK_EQ(h.thumb_rgb[0], 0xFF);                       // left half red
    CHECK_EQ(h.thumb_rgb[(127) * 3 + 2], 0xFF);           // right half blue
    CHECK(out == payload);

    auto cut = file;
    cut.pop_back();
    CHECK(!read_state_file(cut, h, out, err));
    auto bad = file;
    bad[0] = 'X';
    CHECK(!read_state_file(bad, h, out, err));
    CHECK(err.find("not a Nukora") != std::string::npos);
    CHECK(std::memcmp(file.data(), "NUKOSTAT", 8) == 0);
    auto legacy = file;  // a state saved under the working title, Nemu: still read
    std::memcpy(legacy.data(), "NEMUSTAT", 8);
    CHECK(read_state_file(legacy, h, out, err));
    CHECK(out == payload);
    const auto blank = write_state_file("test", 0, VideoFrame{}, payload);  // no picture: no thumbnail
    CHECK(read_state_file(blank, h, out, err));
    CHECK_EQ(h.thumb_w, 0);
    CHECK(out == payload);
  }

  // --- registry: the core most sure of a file wins ---
  {
    CoreRegistry reg;
    auto entry = [](const std::string& id, const std::string& ext, const std::string& magic) {
      CoreEntry e;
      e.info = {id, id + " system", {ext}};
      e.probe = [ext, magic](const u8* d, size_t n, const std::string& name) {
        if (n >= magic.size() && std::string(d, d + magic.size()) == magic) return 2;
        return CoreRegistry::extension(name) == ext ? 1 : 0;
      };
      e.create = [] { return std::unique_ptr<Console>(); };
      return e;
    };
    reg.add(entry("aaa", "aa", "AAAA"));
    reg.add(entry("bbb", "bb", "BBBB"));
    reg.add(entry("bb2", "bb", "B2B2"));  // claims .bb too: a tie by extension goes to the first
    std::string err;
    const std::string a = "AAAA....", b = "BBBB....", none = "????....";
    auto u = [](const std::string& s) { return reinterpret_cast<const u8*>(s.data()); };
    CHECK(reg.detect(u(b), b.size(), "game.aa", err)->info.id == "bbb");   // signature beats extension
    CHECK(reg.detect(u(none), none.size(), "game.BB", err)->info.id == "bbb");  // extension, any case; first of a tie
    CHECK(reg.detect(u(a), a.size(), "x", err)->info.id == "aaa");
    CHECK(reg.detect(u(none), none.size(), "game.zip", err) == nullptr);
    CHECK(err.find(".aa") != std::string::npos && err.find(".bb") != std::string::npos);
    CHECK(reg.find("bbb") != nullptr && reg.find("zzz") == nullptr);
    CHECK(CoreRegistry::extension("dir.v2/game") == "");
    CHECK(CoreRegistry::extension("C:\\roms\\Game.NES") == "nes");
  }
  return test_exit_code("common_test");
}
