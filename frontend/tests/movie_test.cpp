// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Input recordings: the file format; a recording made through a Session
// (inputs every frame, a reset, fast-forward) replays identically from a
// clean power-on; the player's own battery save is neither read nor written
// meanwhile; save states and cheats are refused; a replay ignores the
// player's input; a changed input is caught at the next checkpoint; another
// game's recording is refused. With an SNES game as argument (and the
// firmware folder), the same round trip on it, threaded.
//
//   movie_test [snes_game [firmware_dir]]
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "common/core_registry.h"
#include "common/tests/test_util.h"
#include "frontend/cores.h"
#include "frontend/movie.h"
#include "frontend/session.h"

using namespace emu;
using namespace emu::frontend;
namespace fs = std::filesystem;

namespace {

std::vector<u8> slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void spit(const fs::path& p, const std::vector<u8>& d) {
  std::ofstream f(p, std::ios::binary);
  f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
}

std::vector<u8> test_game(u8 tag) {
  return {'N', 'U', 'K', 'O', 'T', 'E', 'S', 'T', 1, 0, 0, 0, 0, 0, 0, 0, tag};
}

InputState pad(int f) {  // a busy player: the fire button and the stick, changing all the time
  InputState s{};
  s.values[0] = (f % 7) < 3;
  s.values[1] = static_cast<s16>(((f / 30) % 3 - 1) * 9000);
  s.values[2] = static_cast<s16>(((f / 45) % 3 - 1) * 7000);
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  {  // the format
    Movie m;
    m.system_id = "test";
    m.game_name = "game.ntest";
    m.image_crc = 0xDEADBEEF;
    m.image_size = 17;
    m.clock_time = Session::kMovieClock;
    m.core_options = {{"resolution", 1}};
    m.devices = {0, 1};
    m.input_counts = {3, 0};
    m.frame_rate = 50;
    for (int f = 0; f < 1000; ++f) {
      m.frames.push_back(f == 500 ? s16(Movie::kReset) : s16(0));
      const InputState p = pad(f / 10);
      for (int i = 0; i < 3; ++i) m.frames.push_back(p.values[static_cast<size_t>(i)]);
    }
    m.checkpoints = {{600, 0x12345678}, {1000, 0x9ABCDEF0}};
    const auto bytes = m.serialize();
    CHECK(bytes.size() < 1000u * 8 / 4);  // (runs of equal frames: far smaller than raw)
    Movie n;
    std::string err;
    CHECK(n.parse(bytes, err));
    CHECK(n.frames == m.frames && n.checkpoints == m.checkpoints && n.core_options == m.core_options);
    CHECK(n.image_crc == 0xDEADBEEF && n.clock_time == Session::kMovieClock && n.input_counts == m.input_counts);
    CHECK(n.frame_count() == 1000);
    auto cut = bytes;
    cut.resize(cut.size() - 3);
    CHECK(!n.parse(cut, err));
    CHECK(!n.parse({1, 2, 3}, err));
    CHECK(Movie::format_time(3600 * 60, 60) == "1:00:00.000");
    CHECK(Movie::format_time(5025, 60.0988) == "1:23.612");
  }

  const fs::path root = fs::temp_directory_path() / "nukora_movie_test";
  fs::remove_all(root);
  fs::create_directories(root);
  CoreRegistry registry;
  register_cores(registry);
  AudioOutput silent;
  std::vector<std::string> messages;
  {
    spit(root / "game.ntest", test_game(1));
    spit(root / "other.ntest", test_game(2));
    Session::Options opts;
    opts.data_dir = (root / "data").string();
    Session s(silent, registry, opts);
    s.on_message = [&](const std::string& m) { messages.push_back(m); };
    s.on_error = [&](const std::string& m) { messages.push_back("error: " + m); };
    CHECK(s.load((root / "game.ntest").string()));

    // The player's own save: one press of fire.
    s.set_port_input(0, pad(0));
    s.run_step();
    s.flush_saves();
    const std::string sav = s.save_path("sav");
    const auto own_save = slurp(sav);
    CHECK(!own_save.empty() && own_save[0] == 1);

    // Record 1800 frames: a reset at 900, fast-forward for a stretch.
    CHECK(s.record_movie((root / "run.nkr").string(), "tester"));
    CHECK(s.movie_mode() == Session::MovieMode::Recording);
    CHECK(s.frames_run() == 0);
    s.save_state(1);
    CHECK(messages.back().find("Save states are off") != std::string::npos);
    CHECK(!s.set_cheats({Cheat{}}));
    int f = 0;
    while (f < 1800) {
      s.set_port_input(0, pad(f));
      if (f == 900) s.reset();
      s.set_fast_forward(f >= 1200 && f < 1500);
      s.run_step();
      f += s.fast_forward() ? Session::kFastForwardFactor : 1;
    }
    s.set_fast_forward(false);
    const u64 recorded = s.movie_frame();
    CHECK(recorded == static_cast<u64>(f));
    CHECK(s.frames_run() == recorded);
    s.stop_movie();
    CHECK(s.movie_mode() == Session::MovieMode::None);
    CHECK(messages.back().find("Recording saved") != std::string::npos);
    s.flush_saves();
    CHECK(slurp(sav) == own_save);  // (untouched: the run's presses were never written)

    Movie m;
    std::string err;
    CHECK(m.parse(slurp(root / "run.nkr"), err));
    CHECK(m.frame_count() == recorded && m.author == "tester" && m.system_id == "test");
    CHECK(m.checkpoints.size() == recorded / Movie::kCheckpointFrames + (recorded % Movie::kCheckpointFrames ? 1 : 0));
    CHECK(m.clock_time == Session::kMovieClock);
    CHECK((static_cast<u16>(m.frames[900 * m.stride()]) & Movie::kReset) != 0);

    // Replay: the player's input and reset are ignored; identical.
    CHECK(s.play_movie((root / "run.nkr").string()));
    CHECK(s.movie_mode() == Session::MovieMode::Playing && s.movie_length() == recorded);
    for (u64 i = 0; i < recorded + 10; ++i) {
      InputState junk{};
      junk.values[0] = 1;
      junk.values[1] = 30000;
      s.set_port_input(0, junk);
      if (i == 100) s.reset();
      s.run_step();
    }
    CHECK(s.movie_mode() == Session::MovieMode::None);
    CHECK(s.movie_matched());
    CHECK(s.movie_result().find("identical") != std::string::npos);

    // One input changed: caught at the checkpoint after it.
    Movie bad = m;
    bad.frames[1000 * bad.stride() + 2] = 12000;  // (the stick, frame 1000)
    spit(root / "bad.nkr", bad.serialize());
    messages.clear();
    CHECK(s.play_movie((root / "bad.nkr").string()));
    for (u64 i = 0; i < recorded + 10; ++i) s.run_step();
    CHECK(!s.movie_matched());
    bool told = false;
    for (const auto& msg : messages) told = told || msg.find("frames 600-1200") != std::string::npos;
    CHECK(told);

    // Another game's recording: refused, the game left as it was.
    CHECK(s.load((root / "other.ntest").string()));
    messages.clear();
    CHECK(!s.play_movie((root / "run.nkr").string()));
    CHECK(!messages.empty() && messages.back().find("another game") != std::string::npos);
    CHECK(s.movie_mode() == Session::MovieMode::None);

    // A normal load reads the player's save again.
    CHECK(s.load((root / "game.ntest").string()));
    s.flush_saves();
    CHECK(slurp(sav) == own_save);
  }

  if (argc > 1) {  // an SNES game, threaded (the interface's way)
    Session::Options opts;
    opts.data_dir = (root / "data2").string();
    opts.threaded = true;
    opts.pace = false;
    Session s(silent, registry, opts);
    if (argc > 2) {
      fs::create_directories(root / "data2");
      fs::copy(argv[2], root / "data2" / "firmware", fs::copy_options::recursive);
    }
    CHECK(s.load(argv[1]));
    CHECK(s.record_movie((root / "snes.nkr").string()));
    for (int i = 0; s.movie_frame() < 1500 && i < 200000; ++i) {
      InputState p{};
      const u64 fr = s.movie_frame();
      p.values[(fr / 40) % 12] = (fr % 40) < 20;  // a button at a time, pressed and let go
      s.set_port_input(0, p);
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    s.stop_movie();
    for (int i = 0; s.movie_mode() != Session::MovieMode::None && i < 5000; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(fs::exists(root / "snes.nkr"));
    CHECK(s.play_movie((root / "snes.nkr").string()));
    for (int i = 0; s.movie_mode() != Session::MovieMode::None && i < 120000; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(s.movie_matched());
    CHECK(s.movie_result().find("identical") != std::string::npos);
    s.close();
  }
  fs::remove_all(root);
  return test_exit_code("movie_test");
}
