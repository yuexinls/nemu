// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The App against a scripted fake platform and a real emulated NES: a key press
// travels App -> InputMapper -> controller port -> `LDA $4016` in 6502 code.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/tests/test_util.h"
#include "frontend/app.h"
#include "frontend/tests/fake_platform.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::frontend;
using test::FakePlatform;
namespace fs = std::filesystem;
namespace b = emu::nes::button;

namespace {

// Reads the controller into $10 and publishes the finished byte to $11, forever.
const std::vector<u8> kPadReader = {
    0xA9, 0x01, 0x8D, 0x16, 0x40, 0xA9, 0x00, 0x8D, 0x16, 0x40, 0xA2, 0x08,
    0xAD, 0x16, 0x40, 0x4A, 0x66, 0x10, 0xCA, 0xD0, 0xF7,
    0xA5, 0x10, 0x85, 0x11, 0x4C, 0x00, 0x80};
// INC $20 forever: a counter whose value identifies exactly where the machine is.
const std::vector<u8> kCounter = {0xE6, 0x20, 0x4C, 0x00, 0x80};

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

struct Env {
  fs::path dir;
  Env() {
    dir = fs::temp_directory_path() / ("nukora_app_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "data");
  }
  ~Env() { std::error_code ec; fs::remove_all(dir, ec); }
  std::string write_rom(const std::string& name, const std::vector<u8>& code) {
    const auto rom = test::make_nrom(code);
    const fs::path p = dir / name;
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    return p.string();
  }
  std::string data() const { return (dir / "data").string(); }
};

struct Rig {
  FakePlatform platform;
  nes::Nes nes;
  App app;
  explicit Rig(const Env& env, bool pace = false) : app(platform, nes, App::Options{pace, env.data(), false, {}}) {}
};

// Strobes and reads a whole controller port, the way a game would.
u8 read_port(nes::Nes& n, int port) {
  n.bus().write(0x4016, 1);
  n.bus().write(0x4016, 0);
  u8 r = 0;
  for (int i = 0; i < 8; ++i) r |= static_cast<u8>((n.bus().read(0x4016 + port) & 1) << i);
  return r;
}

}  // namespace

int main(int, char**) {
  Env env;
  const std::string pad_rom = env.write_rom("padreader.nes", kPadReader);
  const std::string counter_rom = env.write_rom("counter.nes", kCounter);

  // --- nothing loaded yet ---
  {
    Rig r(env);
    CHECK(r.app.step());
    CHECK_EQ(r.platform.presents, 1);
    CHECK_EQ(r.platform.last_w, 256);
    CHECK_EQ(r.platform.last_h, 240);
    CHECK(contains(r.platform.title, "drop a ROM"));
    r.platform.tap(Key::F5);
    r.app.step();
    CHECK(contains(r.platform.title, "No game loaded"));
    CHECK(!r.app.has_rom());
  }

  // --- keyboard -> controller -> 6502 code ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(pad_rom));
    r.platform.key_down(Key::X);
    r.platform.key_down(Key::Right);
    r.app.step();
    CHECK_EQ(r.nes.bus().peek(0x11), b::A | b::Right);
    r.platform.key_up(Key::X);
    r.app.step();
    CHECK_EQ(r.nes.bus().peek(0x11), b::Right);
    r.platform.key_down(Key::Left);  // Left+Right cancel
    r.app.step();
    CHECK_EQ(r.nes.bus().peek(0x11), 0);
    r.platform.key_up(Key::Left);
    r.platform.key_up(Key::Right);
    r.platform.key_down(Key::Z);
    r.platform.key_down(Key::Return);
    r.platform.key_down(Key::RShift);
    r.app.step();
    CHECK_EQ(r.nes.bus().peek(0x11), b::B | b::Start | b::Select);
  }

  // --- gamepads: slot 0 joins the keyboard on port 1, slot 1 drives port 2 ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(pad_rom));
    r.platform.pad_down(0, PadButton::East);
    r.platform.pad_down(1, PadButton::South);
    r.platform.pad_down(1, PadButton::DpadUp);
    r.app.step();
    CHECK_EQ(read_port(r.nes, 0), b::A);
    CHECK_EQ(read_port(r.nes, 1), b::B | b::Up);
    r.platform.pad_up(1, PadButton::South);
    Event removed;
    removed.type = Event::Type::PadRemoved;
    removed.pad = 1;
    r.platform.events.push_back(removed);  // unplugging releases what it held
    r.app.step();
    CHECK_EQ(read_port(r.nes, 1), 0);
    CHECK(contains(r.platform.title, "disconnected"));
  }
  {
    Rig r(env);  // losing window focus releases everything (the key-up events never arrive)
    CHECK(r.app.load_rom(pad_rom));
    r.platform.key_down(Key::X);
    r.app.step();
    CHECK_EQ(read_port(r.nes, 0), b::A);
    r.platform.simple(Event::Type::FocusLost);
    r.app.step();
    CHECK_EQ(read_port(r.nes, 0), 0);
  }

  // --- pause, fast-forward, reset ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(counter_rom));
    r.app.step();
    r.app.step();
    u64 f = r.nes.bus().ppu().frame();
    r.platform.tap(Key::P);
    const int presents = r.platform.presents;
    r.app.step();
    CHECK(r.app.paused());
    CHECK_EQ(r.nes.bus().ppu().frame(), f);          // no emulation while paused ...
    CHECK_EQ(r.platform.presents, presents + 1);     // ... but the window keeps being redrawn
    r.app.step();
    CHECK_EQ(r.nes.bus().ppu().frame(), f);
    r.platform.tap(Key::R);                          // reset while paused: PC is exactly the reset vector
    const u64 cycles = r.nes.bus().cycles();
    r.app.step();
    CHECK_EQ(r.nes.cpu().regs().pc, 0x8000);
    CHECK_EQ(r.nes.bus().cycles() - cycles, 7);
    r.platform.tap(Key::P);
    r.app.step();
    CHECK(!r.app.paused());
    CHECK_EQ(r.nes.bus().ppu().frame(), f + 1);

    f = r.nes.bus().ppu().frame();
    r.platform.key_down(Key::Tab);
    r.app.step();
    CHECK_EQ(r.nes.bus().ppu().frame(), f + App::kFastForwardFactor);
    r.platform.clock += 3'000'000'000;  // let the "Resumed" notification expire
    r.app.step();                       // (fast-forward is still held: another 4 frames)
    CHECK(contains(r.platform.title, "[fast-forward]"));
    f += App::kFastForwardFactor;
    r.platform.key_up(Key::Tab);
    r.app.step();
    CHECK_EQ(r.nes.bus().ppu().frame(), f + App::kFastForwardFactor + 1);
  }

  // --- save states: restored machine continues exactly like one that never diverged ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(counter_rom));
    for (int i = 0; i < 3; ++i) r.app.step();
    r.platform.tap(Key::F5);
    r.app.step();                       // saves the state after 3 frames, then runs frame 4
    CHECK(fs::exists(r.app.state_path(1)));
    CHECK(contains(r.platform.title, "State saved") || r.platform.titles.size() > 1);
    r.app.step();
    r.app.step();                       // diverge: frames 5 and 6
    r.platform.tap(Key::F8);
    r.app.step();                       // rewinds to "after 3 frames", then runs one frame

    nes::Nes ref;                       // a machine that simply ran 4 frames
    const auto rom = test::make_nrom(kCounter);
    std::string err;
    CHECK(ref.load(rom.data(), rom.size(), err));
    for (int i = 0; i < 4; ++i) ref.run_frame();
    CHECK_EQ(r.nes.bus().cycles(), ref.bus().cycles());
    CHECK_EQ(r.nes.bus().peek(0x20), ref.bus().peek(0x20));
    CHECK_EQ(r.nes.cpu().regs().pc, ref.cpu().regs().pc);
    CHECK_EQ(r.nes.bus().ppu().frame(), ref.bus().ppu().frame());
  }
  {
    Rig r(env);  // slots are separate files; empty and mismatched slots fail politely
    CHECK(r.app.load_rom(counter_rom));
    r.app.step();
    r.platform.tap(Key::Num2);
    r.platform.tap(Key::F5);
    r.app.step();
    CHECK_EQ(r.app.slot(), 2);
    CHECK(fs::exists(r.app.state_path(2)));
    CHECK(!fs::exists(r.app.state_path(3)));
    r.platform.tap(Key::Num3);
    r.platform.tap(Key::F8);
    r.app.step();
    CHECK(contains(r.platform.title, "empty"));

    // The same state file under another game's name must be refused (ROM hash check).
    CHECK(r.app.load_rom(pad_rom));
    r.platform.tap(Key::Num2);
    fs::copy_file(fs::path(env.data()) / "counter.state2", fs::path(env.data()) / "padreader.state2",
                  fs::copy_options::overwrite_existing);
    r.platform.tap(Key::F8);
    r.app.step();
    CHECK(contains(r.platform.title, "wrong game"));
    CHECK(r.nes.bus().peek(0x20) == 0);  // and the running game was not disturbed
  }

  // --- screenshots ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(counter_rom));
    r.app.step();
    r.platform.tap(Key::F12);
    r.app.step();
    const fs::path shot1 = fs::path(env.data()) / "counter_001.png";
    CHECK(fs::exists(shot1));
    std::ifstream png(shot1, std::ios::binary);
    std::vector<unsigned char> head(24);
    png.read(reinterpret_cast<char*>(head.data()), 24);
    CHECK(head[0] == 0x89 && head[1] == 'P' && head[12] == 'I' && head[15] == 'R');  // a PNG, IHDR first
    CHECK(head[16] == 0 && head[17] == 0 && head[18] == 1 && head[19] == 0);      // 256 wide
    CHECK(head[20] == 0 && head[21] == 0 && head[22] == 0 && head[23] == 240);    // 240 high
    r.platform.tap(Key::F12);
    r.app.step();
    CHECK(fs::exists(fs::path(env.data()) / "counter_002.png"));  // never overwrites
  }

  // --- loading games: by drop, and failures that leave the running game alone ---
  {
    Rig r(env);
    CHECK(r.app.load_rom(counter_rom));
    r.platform.drop(pad_rom);
    r.app.step();
    CHECK(contains(r.platform.title, "padreader"));
    CHECK(r.platform.errors.empty());

    r.platform.drop((fs::path(env.dir) / "does_not_exist.nes").string());
    r.app.step();
    CHECK_EQ(r.platform.errors.size(), 1);
    CHECK(contains(r.platform.errors.back(), "Cannot open"));

    const fs::path junk = fs::path(env.dir) / "junk.nes";
    std::ofstream(junk, std::ios::binary) << "this is not a ROM at all, just text";
    r.platform.drop(junk.string());
    r.app.step();
    CHECK_EQ(r.platform.errors.size(), 2);
    CHECK(contains(r.platform.errors.back(), "junk.nes"));
    CHECK(contains(r.platform.title, "padreader"));  // still the game that was running

    auto mapper_rom = test::make_nrom({0xEA});
    mapper_rom[6] = 0xF0;  // mapper 15: not supported yet
    const fs::path m = fs::path(env.dir) / "mapper15.nes";
    std::ofstream(m, std::ios::binary).write(reinterpret_cast<const char*>(mapper_rom.data()), static_cast<std::streamsize>(mapper_rom.size()));
    CHECK(!r.app.load_rom(m.string()));
    CHECK(contains(r.platform.errors.back(), "mapper"));
  }

  // --- window commands ---
  {
    Rig r(env);
    r.platform.tap(Key::F11);
    CHECK(r.app.step());
    CHECK_EQ(r.platform.fullscreen_toggles, 1);
    r.platform.tap(Key::Escape);
    CHECK(!r.app.step());
  }
  {
    Rig r(env);
    r.platform.simple(Event::Type::Quit);
    CHECK(!r.app.step());
  }

  // --- pacing and the FPS readout ---
  {
    Rig r(env, /*pace=*/true);
    CHECK(r.app.load_rom(counter_rom));
    for (int i = 0; i < 180; ++i) r.app.step();  // 3 s: past the "Loaded ..." notification
    CHECK_EQ(r.platform.total_slept, 180 * FramePacer::kNtscFramePeriodNs);
    CHECK(contains(r.platform.title, "60.1 fps"));
  }
  {
    Rig r(env, /*pace=*/false);
    CHECK(r.app.load_rom(counter_rom));
    for (int i = 0; i < 10; ++i) r.app.step();
    CHECK_EQ(r.platform.total_slept, 0);
  }
  // --- battery saves: <rom>.sav is read at load and written back when it changes ---
  {
    // STA $6000 with $5A once, then loop forever.
    auto battery_rom = test::make_nrom({0xA9, 0x5A, 0x8D, 0x00, 0x60, 0x4C, 0x05, 0x80});
    battery_rom[6] |= 0x02;
    const fs::path rom_path = env.dir / "zelda.nes";
    std::ofstream(rom_path, std::ios::binary)
        .write(reinterpret_cast<const char*>(battery_rom.data()), static_cast<std::streamsize>(battery_rom.size()));
    const fs::path sav = fs::path(env.data()) / "zelda.sav";
    auto read_sav = [&] {
      std::ifstream f(sav, std::ios::binary);
      return std::vector<u8>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    {
      Rig r(env);
      CHECK(r.app.load_rom(rom_path.string()));
      CHECK(r.app.save_ram_path() == sav.string());
      r.app.step();
      CHECK(!fs::exists(sav));                                  // changed, but not checked yet
      for (int i = 1; i < App::kSaveRamCheckFrames; ++i) r.app.step();
      CHECK(fs::exists(sav));                                   // written after a second of play
      CHECK_EQ(read_sav().size(), 8192u);
      CHECK_EQ(read_sav()[0], 0x5A);
      CHECK(!fs::exists(sav.string() + ".tmp"));
      r.nes.bus().write(0x6002, 0x33);
      r.platform.tap(Key::Escape);
      CHECK(!r.app.step());                                     // quitting writes it at once
      CHECK_EQ(read_sav()[2], 0x33);
    }
    {
      Rig r(env);
      CHECK(r.app.load_rom(rom_path.string()));
      CHECK_EQ(r.nes.bus().read(0x6002), 0x33);                 // restored before the first frame
      r.nes.bus().write(0x6003, 0x44);
    }                                                           // destroying the App writes it
    CHECK_EQ(read_sav()[3], 0x44);
    {
      Rig r(env);
      CHECK(r.app.load_rom(rom_path.string()));
      r.nes.bus().write(0x6004, 0x55);
      CHECK(r.app.load_rom(counter_rom));                       // switching games writes the old one
      CHECK_EQ(read_sav()[4], 0x55);
      for (int i = 0; i < 2 * App::kSaveRamCheckFrames; ++i) r.app.step();
      CHECK(!fs::exists(fs::path(env.data()) / "counter.sav"));  // no battery: never a .sav
    }
    {
      std::ofstream(sav, std::ios::binary | std::ios::trunc).write(std::string(16384, '\x01').data(), 16384);
      Rig r(env);
      CHECK(r.app.load_rom(rom_path.string()));
      r.app.step();
      CHECK(contains(r.platform.title, "wrong size"));
      CHECK_EQ(r.nes.bus().read(0x6002), 0x00);                 // not loaded
    }
  }
  // --- sound: queued per frame, rate control, mute, pause, fast-forward ---
  {
    // A 440 Hz square on pulse 1, then loop forever.
    const std::string tone_rom = env.write_rom(
        "tone.nes", {0xA9, 0x01, 0x8D, 0x15, 0x40, 0xA9, 0xBF, 0x8D, 0x00, 0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0xA9,
                     0x08, 0x8D, 0x03, 0x40, 0x4C, 0x14, 0x80});
    {
      Rig r(env);
      CHECK_EQ(r.platform.audio_rate, 48000);
      CHECK(r.app.audio_available());
      CHECK(r.app.load_rom(tone_rom));
      CHECK(r.platform.audio_clears >= 1);       // loading starts from an empty queue
      r.app.step();
      // primed with 1200 frames of silence, then one frame's worth (~800)
      CHECK(r.platform.queued_frames > 1900 && r.platform.queued_frames < 2100);
      for (int i = 0; i < 10; ++i) {
        r.platform.play(800);
        r.app.step();
      }
      bool sound = false;
      for (s16 v : r.platform.audio) sound |= v != 0;
      CHECK(sound);

      // Volume: the same tone at 50% is the full-volume samples halved; 0% is silence.
      {
        Rig half(env), silent(env);
        half.app.session().set_volume(50);
        silent.app.session().set_volume(-5);  // clamped to 0
        CHECK_EQ(half.app.session().volume(), 50);
        CHECK_EQ(silent.app.session().volume(), 0);
        Rig full(env);
        for (Rig* x : {&full, &half, &silent}) {
          CHECK(x->app.load_rom(tone_rom));
          for (int i = 0; i < 6; ++i) {
            x->app.step();
            x->platform.play(800);
          }
        }
        CHECK(!full.platform.audio.empty() && full.platform.audio.size() == half.platform.audio.size());
        bool halved = true, quiet = true, loud = false;
        for (size_t i = 0; i < full.platform.audio.size(); ++i) {
          halved &= half.platform.audio[i] == static_cast<s16>(full.platform.audio[i] * 50 / 100);
          loud |= full.platform.audio[i] != 0;
        }
        for (s16 v : silent.platform.audio) quiet &= v == 0;
        CHECK(halved && loud && quiet);
      }

      // Rate control: a long queue slows production, a short one speeds it up.
      auto produced_over = [&](u64 hold_queue_at, int frames) {
        const size_t before = r.platform.audio.size();
        for (int i = 0; i < frames; ++i) {
          r.platform.queued_frames = hold_queue_at;
          r.app.step();
        }
        return (r.platform.audio.size() - before) / 2;
      };
      produced_over(7000, 2);
      CHECK(std::abs(r.app.audio_rate_scale() - (1 - App::kMaxRateAdjust)) < 1e-9);
      const size_t slow = produced_over(7000, 120);
      produced_over(1, 2);
      // queue after this frame ~ 801 of a 2400 target: error ~ 0.67 -> scale ~ 1.0033
      CHECK(r.app.audio_rate_scale() > 1.003 && r.app.audio_rate_scale() < 1.004);
      const size_t fast = produced_over(1, 120);
      CHECK(fast > slow + 400);                  // 1 % of 96000 frames ~ 960
      const double expect_slow = 120 * 800.0 * (1 - App::kMaxRateAdjust);
      CHECK(std::abs(static_cast<double>(slow) - expect_slow) < 900);

      // A queue far too long (the app stalled) is dropped rather than played late.
      const int clears = r.platform.audio_clears;
      r.platform.queued_frames = 20000;
      r.app.step();
      CHECK_EQ(r.platform.audio_clears, clears + 1);

      // Pause: nothing is produced or queued.
      r.platform.tap(Key::P);
      r.app.step();
      size_t before = r.platform.audio.size();
      for (int i = 0; i < 5; ++i) r.app.step();
      CHECK_EQ(r.platform.audio.size(), before);
      r.platform.tap(Key::P);
      r.app.step();

      // Fast-forward: silent, and no backlog afterwards.
      r.platform.key_down(Key::Tab);
      before = r.platform.audio.size();
      for (int i = 0; i < 5; ++i) r.app.step();
      CHECK_EQ(r.platform.audio.size(), before);
      r.platform.key_up(Key::Tab);
      r.platform.queued_frames = 2400;
      r.app.step();
      CHECK((r.platform.audio.size() - before) / 2 < 900);

      // Mute: the queue is cut at once and stays empty until unmuted.
      const int clears2 = r.platform.audio_clears;
      r.platform.tap(Key::M);
      r.app.step();
      CHECK(r.app.muted());
      CHECK(contains(r.platform.title, "Sound off"));
      CHECK_EQ(r.platform.audio_clears, clears2 + 1);
      before = r.platform.audio.size();
      for (int i = 0; i < 5; ++i) r.app.step();
      CHECK_EQ(r.platform.audio.size(), before);
      r.platform.tap(Key::M);
      r.app.step();
      CHECK(!r.app.muted());
      CHECK(r.platform.audio.size() > before);
    }
    {
      Rig r(env);  // no audio device: runs silently
      r.platform.has_audio = false;
      App app(r.platform, r.nes, App::Options{false, env.data(), false, {}});
      CHECK(!app.audio_available());
      CHECK(app.load_rom(tone_rom));
      for (int i = 0; i < 5; ++i) app.step();
      CHECK(r.platform.audio.empty());
      r.platform.tap(Key::M);
      r.platform.tap(Key::M);
      app.step();
      CHECK(contains(r.platform.title, "no audio device"));
    }
    {
      FakePlatform platform;  // --mute
      nes::Nes n;
      App::Options o{false, env.data(), false, {}};
      o.mute = true;
      App app(platform, n, o);
      CHECK(app.load_rom(tone_rom));
      for (int i = 0; i < 5; ++i) app.step();
      CHECK(app.muted());
      CHECK(platform.audio.empty());
    }
  }
  return test_exit_code("app_test");
}
