// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The App as the real program runs it: cores picked by a registry holding the
// NES and the test console, so everything system-specific (frame rate, audio
// rate, resolution, input devices, save memories, options) varies under it.
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/tests/test_util.h"
#include "frontend/paths.h"
#include "frontend/app.h"
#include "frontend/cores.h"
#include "frontend/tests/fake_platform.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"
#include "testcore/testcore.h"

using namespace emu;
using namespace emu::frontend;
using test::FakePlatform;
namespace fs = std::filesystem;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

struct Env {
  fs::path dir;
  CoreRegistry cores;
  Env() {
    dir = fs::temp_directory_path() / ("nukora_host_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    register_cores(cores);
  }
  ~Env() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  std::string write(const std::string& name, const std::vector<u8>& data) const {
    const fs::path p = dir / name;
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return p.string();
  }
  std::vector<u8> read(const std::string& name) const {
    std::ifstream f(dir / name, std::ios::binary);
    return std::vector<u8>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  }
};

std::vector<u8> test_game(u8 version = 1) {
  std::vector<u8> g = {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T', version, 0, 0, 0, 0, 0, 0, 0, 9, 8, 7};
  return g;
}

struct Rig {
  FakePlatform platform;
  App app;
  Rig(const Env& env, App::Options o = {false, "", false, {}}) : app(platform, env.cores, std::move(o)) {}
  testcore::TestConsole* test() { return dynamic_cast<testcore::TestConsole*>(app.console()); }
};

}  // namespace

int main(int, char**) {
  Env env;
  const std::string tgame = env.write("tgame.ntest", test_game());
  const std::string ngame = env.write("ngame.nes", test::make_nrom({0x4C, 0x00, 0x80}));

  {  // nothing loaded: no core, no audio device yet, a blank picture
    Rig r(env);
    CHECK(r.app.console() == nullptr);
    CHECK(r.app.step());
    CHECK_EQ(r.platform.audio_rate, 0);
    CHECK(r.platform.last_w == 256 && r.platform.last_h == 240);
    r.platform.tap(Key::F5);
    r.app.step();
    CHECK(contains(r.platform.title, "No game loaded"));
  }

  {  // the test console: its own rates, resolution and display size; switching to the NES and back
    Rig r(env);
    CHECK(r.app.load_rom(tgame));
    CHECK(r.app.console() && r.app.console()->system().id == "test");
    CHECK_EQ(r.platform.audio_rate, 44100);
    r.app.step();
    CHECK(r.platform.last_w == 320 && r.platform.last_h == 240);
    CHECK(r.platform.queued_frames > 1200);  // ~25 ms primer at 44.1 kHz + one frame (882)
    Console* first = r.app.console();

    CHECK(r.app.load_rom(ngame));
    CHECK(r.app.console()->system().id == "nes");
    CHECK(r.app.console() != first);       // a new core for another system
    CHECK_EQ(r.platform.audio_rate, 48000);  // and the audio reopened at its rate
    r.app.step();
    CHECK(r.platform.last_w == 256 && r.platform.last_h == 240);
    Console* nes = r.app.console();
    CHECK(r.app.load_rom(ngame));           // same system again: the same core is reused
    CHECK(r.app.console() == nes);

    // A file nothing recognizes: an error, and the running game stays.
    const std::string junk = env.write("junk.zip", {1, 2, 3, 4, 5, 6, 7, 8});
    CHECK(!r.app.load_rom(junk));
    CHECK_EQ(r.platform.errors.size(), 1u);
    CHECK(contains(r.platform.errors.back(), "not a game file"));
    CHECK(contains(r.platform.errors.back(), ".ntest"));
    CHECK(r.app.console() == nes);
    // A file for a known system that its core rejects: likewise.
    const std::string broken = env.write("broken.ntest", test_game(7));
    CHECK(!r.app.load_rom(broken));
    CHECK(r.app.console() == nes && r.app.has_rom());
    // The signature wins over the extension.
    const std::string disguised = env.write("disguised.nes", test_game());
    CHECK(r.app.load_rom(disguised));
    CHECK(r.app.console()->system().id == "test");
  }

  {  // pacing follows the core's frame rate: 50 Hz -> 20 ms a frame
    Rig r(env, App::Options{true, "", false, {}});
    CHECK(r.app.load_rom(tgame));
    r.app.step();
    const u64 slept0 = r.platform.total_slept;
    for (int i = 0; i < 50; ++i) r.app.step();
    CHECK_EQ(r.platform.total_slept - slept0, 50u * 20000000u);
  }

  {  // core options from the command line; frames shown at their display size
    App::Options o{false, "", false, {}};
    o.core_options = {{"resolution", testcore::TestConsole::HiRes}, {"no_such_option", 3}};
    Rig r(env, o);
    CHECK(r.app.load_rom(tgame));
    r.app.step();
    CHECK(r.platform.last_w == 640 && r.platform.last_h == 480);
    CHECK(r.platform.last_display_w == 320 && r.platform.last_display_h == 240);
  }

  {  // analog input reaches an analog device; Fire is the A role (keyboard X)
    Rig r(env);
    CHECK(r.app.load_rom(tgame));
    r.platform.pad_axis(0, PadAxis::LeftX, 32767);
    r.app.step();
    CHECK_EQ(r.test()->cursor_x(), 160 + 7);
    r.platform.pad_axis(0, PadAxis::LeftX, 0);
    r.platform.key_down(Key::Up);           // the D-pad stands in for a centred stick
    r.app.step();
    CHECK_EQ(r.test()->cursor_y(), 120 - 7);
    r.platform.key_up(Key::Up);
  }

  {  // two battery memories: two files, written and read back
    Rig r(env);
    CHECK(r.app.load_rom(tgame));
    r.app.step();                           // (a press on frame 0 would stamp 0: no change to save)
    r.platform.key_down(Key::X);
    r.app.step();
    r.platform.key_up(Key::X);
    for (int i = 0; i < App::kSaveRamCheckFrames; ++i) r.app.step();
    CHECK(r.app.save_path("eep") == (env.dir / "tgame.eep").string());
    const auto sav = env.read("tgame.sav"), eep = env.read("tgame.eep");
    CHECK_EQ(sav.size(), testcore::TestConsole::kSavSize);
    CHECK_EQ(eep.size(), testcore::TestConsole::kEepSize);
    CHECK(!sav.empty() && sav[0] == 1);
    CHECK(!eep.empty() && eep[0] == 1);     // pressed on frame 1
  }
  {
    Rig r(env);  // read back at load
    CHECK(r.app.load_rom(tgame));
    MemoryRegion sram;
    for (auto& m : r.app.console()->memory_regions())
      if (m.id == "sram") sram = m;
    CHECK(sram.data && sram.data[0] == 1);
    env.write("tgame.eep", std::vector<u8>(4096, 1));  // too large for the EEPROM: ignored
    CHECK(r.app.load_rom(tgame));
    r.app.step();
    CHECK(contains(r.platform.title, "tgame.eep: wrong size"));
  }

  {  // M12 layout: data_dir/{saves,states,screenshots}/<system>/, old files copied in once,
     // and a folder name outside ASCII (a UTF-8 std::string all the way through)
    const fs::path games = env.dir / utf8_path("Jeux vidéo");
    fs::create_directories(games);
    const fs::path game = games / "Zelda.ntest";
    std::ofstream(game, std::ios::binary).write(reinterpret_cast<const char*>(test_game().data()), 19);
    std::vector<u8> old_sav(testcore::TestConsole::kSavSize, 0);
    old_sav[0] = 42;
    std::ofstream(games / "Zelda.sav", std::ios::binary).write(reinterpret_cast<const char*>(old_sav.data()), static_cast<std::streamsize>(old_sav.size()));
    std::ofstream(games / "Zelda.state3", std::ios::binary) << "old state";
    const fs::path data = env.dir / utf8_path("Données");
    App::Options o{false, utf8_string(data), false, {}};
    o.organized = true;
    o.import_beside_game = true;
    {
      Rig r(env, o);
      CHECK(r.app.load_rom(utf8_string(game)));
      CHECK(r.app.save_path("sav") == utf8_string(data / "saves" / "test" / "Zelda.sav"));
      CHECK(r.app.state_path(2) == utf8_string(data / "states" / "test" / "Zelda.state2"));
      CHECK(fs::exists(data / "saves" / "test" / "Zelda.sav"));      // imported...
      CHECK(fs::exists(data / "states" / "test" / "Zelda.state3"));
      CHECK(fs::exists(games / "Zelda.sav"));                         // ... by copying
      CHECK(!fs::exists(data / "saves" / "test" / "Zelda.eep"));      // nothing to import
      r.app.step();
      CHECK(contains(r.platform.title, "Imported Zelda.state3"));     // the last message shows
      MemoryRegion sram;
      for (auto& m : r.app.console()->memory_regions())
        if (m.id == "sram") sram = m;
      CHECK(sram.data && sram.data[0] == 42);                         // and used
      r.platform.tap(Key::F5);                                        // slot 1
      r.app.step();
      CHECK(fs::exists(data / "states" / "test" / "Zelda.state1"));
      r.platform.tap(Key::F12);
      r.app.step();
      CHECK(fs::exists(data / "screenshots" / "test" / "Zelda_001.png"));
      CHECK(!fs::exists(games / "Zelda.state1"));                     // the game's folder stays untouched
    }
    old_sav[0] = 7;  // an import happens once: the data folder's copy wins from then on
    std::ofstream(games / "Zelda.sav", std::ios::binary).write(reinterpret_cast<const char*>(old_sav.data()), static_cast<std::streamsize>(old_sav.size()));
    {
      Rig r(env, o);
      CHECK(r.app.load_rom(utf8_string(game)));
      MemoryRegion sram;
      for (auto& m : r.app.console()->memory_regions())
        if (m.id == "sram") sram = m;
      CHECK(sram.data && sram.data[0] == 42);
      r.app.step();
      CHECK(!contains(r.platform.title, "Imported"));
    }
    o.import_beside_game = false;  // and without import: nothing copied
    const fs::path game2 = games / "Other.ntest";
    fs::copy_file(game, game2);
    fs::copy_file(games / "Zelda.sav", games / "Other.sav");
    {
      Rig r(env, o);
      CHECK(r.app.load_rom(utf8_string(game2)));
      CHECK(!fs::exists(data / "saves" / "test" / "Other.sav"));
    }
  }

  {  // save states carry the system: a slot from another system is refused by name
    Rig r(env);
    const std::string same_t = env.write("same.ntest", test_game());
    const std::string same_n = env.write("same.nes", test::make_nrom({0x4C, 0x00, 0x80}));
    CHECK(r.app.load_rom(same_t));
    r.platform.tap(Key::F5);
    r.app.step();
    CHECK(contains(r.platform.title, "State saved"));
    CHECK(r.app.load_rom(same_n));
    r.platform.tap(Key::F8);
    r.app.step();
    CHECK(contains(r.platform.title, "is a test state, not nes"));
    env.write("same.state1", {1, 2, 3, 4});  // an old, headerless state
    r.platform.tap(Key::F8);
    r.app.step();
    CHECK(contains(r.platform.title, "not a Nukora save state"));
    CHECK(r.app.load_rom(same_t));
    r.platform.tap(Key::F5);
    r.app.step();
    r.platform.tap(Key::F8);
    r.app.step();
    CHECK(contains(r.platform.title, "State loaded"));
  }

  {  // patches beside the game are applied in memory
    // An IPS that turns a version-2 file (which the core rejects) into version 1.
    const std::string v2 = env.write("hack.ntest", test_game(2));
    std::vector<u8> ips = {'P', 'A', 'T', 'C', 'H', 0, 0, 8, 0, 1, 1, 'E', 'O', 'F'};
    env.write("hack.ips", ips);
    Rig r(env);
    CHECK(r.app.load_rom(v2));
    r.app.step();
    CHECK(contains(r.platform.title, "patched with hack.ips"));
    CHECK(env.read("hack.ntest")[8] == 2);  // the file itself is untouched
    // A BPS for another ROM: refused, with the reason, and nothing loaded.
    const std::string other = env.write("other.ntest", test_game());
    std::vector<u8> bps = {'B', 'P', 'S', '1', 0x80, 0x80, 0x80};
    for (int i = 0; i < 12; ++i) bps.push_back(0);
    env.write("other.bps", bps);
    Rig r2(env);
    CHECK(!r2.app.load_rom(other));
    CHECK(!r2.platform.errors.empty() && contains(r2.platform.errors.back(), "other.bps"));
    CHECK(!r2.app.has_rom());
  }
  {  // threaded mode: the same program with the console on its own thread
    App::Options o{false, "", false, {}};
    o.threaded = true;
    Rig r(env, o);
    const std::string thr = env.write("thr.ntest", test_game());
    CHECK(!r.app.threaded());                                      // nothing to run yet
    CHECK(r.app.load_rom(thr));
    CHECK(r.app.threaded());
    auto pump_until = [&](auto done) {
      for (int i = 0; i < 4000; ++i) {
        r.app.step();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
      return false;
    };
    CHECK(pump_until([&] { return r.platform.last_w == 320; }));  // frames come from the worker
    r.platform.key_down(Key::X);                                   // Fire, through the worker's input
    CHECK(pump_until([&] { return r.platform.presents > 40; }));
    r.platform.key_up(Key::X);
    r.platform.tap(Key::F5);
    CHECK(pump_until([&] { return contains(r.platform.title, "State saved"); }));
    r.platform.tap(Key::F8);
    CHECK(pump_until([&] { return contains(r.platform.title, "State loaded"); }));
    CHECK(r.app.load_rom(ngame));                                  // switching systems mid-run
    CHECK(r.app.threaded());
    CHECK(pump_until([&] { return r.platform.last_w == 256; }));
    const std::string junk = env.write("junk2.zip", {1, 2, 3});
    CHECK(!r.app.load_rom(junk));                                  // a failed load: the old game runs on
    CHECK(r.app.threaded());
    CHECK(r.app.console()->system().id == "nes");
    CHECK(r.app.load_rom(thr));
    CHECK(pump_until([&] { return r.platform.last_w == 320; }));
    r.platform.tap(Key::Escape);
    CHECK(!r.app.step());                                          // quitting stops the worker ...
    const auto sav = env.read("thr.sav");                          // ... and writes the saves
    CHECK(!sav.empty() && sav[0] >= 1);
  }
  return test_exit_code("host_test");
}
