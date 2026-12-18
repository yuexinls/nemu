// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The test console through the Console interface only, the way a frontend
// sees it.
#include <string>
#include <vector>

#include "common/tests/test_util.h"
#include "testcore/testcore.h"

using namespace emu;
using testcore::TestConsole;

namespace {

std::vector<u8> game(const std::vector<u8>& data = {1, 2, 3}) {
  std::vector<u8> g = {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T', 1, 0, 0, 0, 0, 0, 0, 0};
  g.insert(g.end(), data.begin(), data.end());
  return g;
}

MemoryRegion region(Console& c, const std::string& id) {
  for (auto& r : c.memory_regions())
    if (r.id == id) return r;
  return {};
}

}  // namespace

int main(int, char**) {
  {  // loading
    TestConsole c;
    std::string err;
    CHECK(!c.loaded());
    const auto g = game();
    CHECK(c.load(g.data(), g.size(), err));
    CHECK(c.loaded());
    auto bad = g;
    bad[0] = 'X';
    CHECK(!c.load(bad.data(), bad.size(), err));
    CHECK(err.find("NUKOTEST") != std::string::npos);
    auto v2 = g;
    v2[8] = 2;
    CHECK(!c.load(v2.data(), v2.size(), err));
    CHECK(c.loaded());  // a failed load keeps the previous game
    CHECK(c.system().id == "test");
  }
  {  // video: resolutions and display size
    TestConsole c;
    std::string err;
    const auto g = game();
    c.load(g.data(), g.size(), err);
    VideoFrame v = c.video();
    CHECK(v.pixels && v.width == 320 && v.height == 240 && v.pitch == 320);
    CHECK(v.display_width == 320 && v.display_height == 240);
    CHECK(c.set_option("resolution", TestConsole::HiRes));
    v = c.video();
    CHECK(v.width == 640 && v.height == 480 && v.pitch == 640);
    CHECK(v.display_width == 320 && v.display_height == 240);  // same picture size on screen
    CHECK(c.set_option("resolution", TestConsole::Alternating));
    CHECK(!c.hires());
    for (int i = 0; i < 50; ++i) c.run_frame();
    CHECK(c.hires());                                          // second 2: hi-res
    for (int i = 0; i < 50; ++i) c.run_frame();
    CHECK(!c.hires());
    CHECK(!c.set_option("resolution", 3));
    CHECK(!c.set_option("speed", 0));
    CHECK_EQ(c.options()[0].value, TestConsole::Alternating);
    CHECK(c.frame_rate() == 50.0);
  }
  {  // input: the stick moves the cursor; Fire is counted into the battery memories
    TestConsole c;
    std::string err;
    const auto g = game();
    c.load(g.data(), g.size(), err);
    const auto ports = c.ports();
    CHECK_EQ(ports.size(), 2u);
    CHECK(ports[0].devices[0].inputs[1].axis && ports[0].devices[0].inputs[1].roles[0] == Role::StickX);
    InputState s;
    s.values[1] = 32767;   // full right
    s.values[2] = -16384;  // half up
    c.set_input(0, s);
    c.run_frame();
    CHECK_EQ(c.cursor_x(), 160 + 7);
    CHECK_EQ(c.cursor_y(), 120 - 4);
    s = InputState{};
    s.values[0] = 1;
    c.set_input(0, s);
    c.run_frame();
    c.run_frame();          // held: counts once
    c.set_input(0, InputState{});
    c.run_frame();
    c.set_input(0, s);
    c.run_frame();
    MemoryRegion sav = region(c, "sram"), eep = region(c, "eeprom"), wram = region(c, "wram");
    CHECK(sav.persistent && sav.file_ext == "sav" && sav.size == TestConsole::kSavSize);
    CHECK(eep.persistent && eep.file_ext == "eep" && eep.size == TestConsole::kEepSize);
    CHECK(!wram.persistent && wram.mapped);
    CHECK_EQ(sav.data[0], 2);             // two presses
    CHECK_EQ(eep.data[0], 4);             // the second press was on frame 4
    CHECK_EQ(wram.data[0], 5);            // frames run
    // Port 2: a digital pad by default, or nothing.
    CHECK_EQ(c.plugged(1), 0);
    CHECK(c.plug(1, 1));
    CHECK_EQ(c.plugged(1), 1);
    CHECK(!c.plug(1, 2));
    CHECK(!c.plug(2, 0));
    CHECK(c.ports()[1].devices[1].inputs.empty());
  }
  {  // audio: 882 frames per video frame at 44.1 kHz, stretched by the rate scale
    TestConsole c;
    std::string err;
    const auto g = game();
    c.load(g.data(), g.size(), err);
    CHECK_EQ(c.audio_sample_rate(), 44100);
    std::vector<s16> buf(2 * 100000);
    for (int i = 0; i < 50; ++i) c.run_frame();
    CHECK_EQ(c.drain_audio(buf.data(), 100000), 44100u);
    c.set_audio_rate_scale(1.005);
    for (int i = 0; i < 50; ++i) c.run_frame();
    const size_t n = c.drain_audio(buf.data(), 100000);
    CHECK(n >= 44320 && n <= 44322);
    CHECK(buf[0] == buf[1]);              // mono duplicated
    for (int i = 0; i < 200; ++i) c.run_frame();  // nobody drains: capped at 2 seconds
    CHECK_EQ(c.drain_audio(buf.data(), 100000), 88200u);
  }
  {  // save states: round trip, refusal leaves the machine as it was
    TestConsole a, b;
    std::string err;
    const auto g = game();
    a.load(g.data(), g.size(), err);
    b.load(g.data(), g.size(), err);
    InputState s;
    s.values[1] = 9000;
    s.values[0] = 1;
    a.set_input(0, s);
    for (int i = 0; i < 7; ++i) a.run_frame();
    std::vector<u8> state;
    a.save_state(state);
    CHECK(b.load_state(state));
    CHECK_EQ(b.cursor_x(), a.cursor_x());
    CHECK_EQ(b.frame_count(), 7u);
    CHECK_EQ(region(b, "sram").data[0], 1);
    auto broken = state;
    broken.pop_back();
    b.run_frame();
    CHECK(!b.load_state(broken));
    CHECK_EQ(b.frame_count(), 8u);        // untouched by the failed load
  }
  return test_exit_code("testcore_test");
}
