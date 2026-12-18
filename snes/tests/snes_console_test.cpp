// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SNES as frontends see it (snes/core/snes_console.h): loading (and
// refusing), the picture's size, sound at 48 kHz, the controllers, save
// states, memory regions, cheats, the region option, and the registry. Also
// the stereo resampler on its own (a tone keeps its pitch and level).
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "common/stereo_resampler.h"
#include "common/tests/test_util.h"
#include "frontend/cores.h"
#include "snes/core/snes_console.h"
#include "snes/tests/snes_rom_builder.h"

using namespace emu;
using namespace emu::snes;
using emu::snes::testing::RomBuilder;

namespace {

RomBuilder program(u8 chipset = 0x02, u8 ram_size = 0x03) {
  RomBuilder b;
  b.rom[0x7FD6] = chipset;   // ROM + RAM + battery
  b.rom[0x7FD8] = ram_size;  // 8 KiB
  b.native();
  b.loop();
  return b;
}

bool load(SnesConsole& c, const std::vector<u8>& rom, std::string& error) { return c.load(rom.data(), rom.size(), error); }

}  // namespace

int main(int, char**) {
  // --- the resampler: a 1 kHz tone at 32040 Hz becomes a 1 kHz tone at 48 kHz ---
  {
    StereoResampler r;
    r.configure(32040, 48000);
    std::vector<s16> in(2 * 32040);
    for (int i = 0; i < 32040; ++i) {
      in[static_cast<size_t>(2 * i)] = static_cast<s16>(16000 * std::sin(2 * 3.14159265358979 * 1000 * i / 32040.0));
      in[static_cast<size_t>(2 * i + 1)] = static_cast<s16>(-in[static_cast<size_t>(2 * i)]);
    }
    for (size_t at = 0; at < in.size() / 2; at += 534) r.push(&in[2 * at], std::min<size_t>(534, in.size() / 2 - at));
    std::vector<s16> out(2 * 50000);
    const size_t n = r.read(out.data(), 50000);
    std::printf("resampled %zu frames from 32040\n", n);
    CHECK(n > 47950 && n < 48050);  // (give or take the filter's delay)
    int crossings = 0, peak = 0;
    bool mirrored = true;
    for (size_t i = 1000; i + 1 < n - 1000; ++i) {
      if ((out[2 * i] < 0) != (out[2 * i + 2] < 0)) ++crossings;
      peak = std::max(peak, std::abs(static_cast<int>(out[2 * i])));
      mirrored &= std::abs(out[2 * i] + out[2 * i + 1]) <= 1;
    }
    const double seconds = static_cast<double>(n - 2001) / 48000;
    std::printf("resampled tone: %.1f Hz, peak %d\n", crossings / 2.0 / seconds, peak);
    CHECK(std::abs(crossings / 2.0 / seconds - 1000) < 5);
    CHECK(peak > 15800 && peak < 16200);
    CHECK(mirrored);  // channels stay apart
    // A rate scale makes more output per input second.
    r.clear();
    r.set_rate_scale(1.005);
    r.push(in.data(), 32040);
    CHECK(r.available() > 48150);
  }

  // --- loading, the picture, sound ---
  {
    SnesConsole c;
    CHECK(c.system().id == "snes");
    CHECK(c.system().pixel_aspect > 1.14 && c.system().pixel_aspect < 1.15);
    std::string error;
    CHECK(!c.loaded());
    CHECK(load(c, program().rom, error));
    CHECK(c.loaded());
    CHECK(std::abs(c.frame_rate() - 60.0988) < 0.001);
    c.run_frame();
    const VideoFrame v = c.video();
    CHECK(v.width == 256 && v.height == 224 && v.display_width == 256 && v.display_height == 224);
    std::vector<s16> buf(2 * 4096);
    while (c.drain_audio(buf.data(), 4096) > 0) {
    }
    size_t total = 0;
    for (int f = 0; f < 120; ++f) {
      c.run_frame();
      for (size_t k; (k = c.drain_audio(buf.data(), 4096)) > 0;) total += k;
    }
    const double per_second = static_cast<double>(total) / (120 / c.frame_rate());
    std::printf("audio: %.0f frames a second\n", per_second);
    CHECK(std::abs(per_second - 48000) < 200);
    CHECK_EQ(c.audio_sample_rate(), 48000);

    // A bad file leaves the game running.
    const std::vector<u8> junk(100, 0);
    CHECK(!load(c, junk, error));
    CHECK(c.loaded());
    // A cartridge with a coprocessor is refused, by name.
    CHECK(!load(c, program(0x03).rom, error));  // DSP
    CHECK(error.find("DSP") != std::string::npos);
    RomBuilder st = program(0xF3);
    st.rom[0x7FBF] = 0x02;  // ($FFBF: ST018, not run)
    CHECK(!load(c, st.rom, error));
    CHECK(error.find("ST018") != std::string::npos);
    RomBuilder cx4 = program(0xF3);
    cx4.rom[0x7FBF] = 0x10;  // ($FFBF: CX4) without cx4.rom in the firmware folder: named
    CHECK(!load(c, cx4.rom, error));
    CHECK(error.find("cx4.rom") != std::string::npos);
    CHECK(c.loaded());
    // The Super FX runs (M20): its cartridge loads, with its game pak RAM as the .srm.
    RomBuilder fx = program(0x15);
    fx.rom[0x7FBD] = 0x05;
    CHECK(load(c, fx.rom, error));
    CHECK(c.snes().gsu() != nullptr);
    const auto regions = c.memory_regions();
    CHECK(regions.size() == 2 && regions[1].size == 0x8000 && regions[1].persistent);
    // The SA-1 runs (M22): BW-RAM is the .srm.
    RomBuilder sa = program(0x35);
    sa.rom[0x7FD5] = 0x23;
    sa.rom[0x7FD8] = 0x03;
    CHECK(load(c, sa.rom, error));
    CHECK(c.snes().sa1() != nullptr);
    const auto sa_regions = c.memory_regions();
    CHECK(sa_regions.size() == 2 && sa_regions[1].size == 0x2000 && sa_regions[1].persistent);
    // An SPC7110 with its clock ($F9: RAM, battery, RTC): the RAM is the .srm, the clock the .rtc.
    RomBuilder sp = program(0xF9);
    std::vector<u8> big(0x200000, 0);
    std::copy(sp.rom.begin(), sp.rom.end(), big.begin());
    big[0x7FD5] = 0x20;
    big[0x7FD8] = 0x03;
    big[0x7FBF] = 0x00;
    CHECK(load(c, big, error));
    CHECK(c.snes().spc7110() != nullptr);
    bool srm = false, rtc = false;
    for (const auto& r : c.memory_regions()) {
      srm = srm || (r.file_ext == "srm" && r.persistent && r.size == 0x2000);
      rtc = rtc || (r.file_ext == "rtc" && r.persistent && r.size == 64);
    }
    CHECK(srm && rtc);
  }

  // --- controllers ---
  {
    SnesConsole c;
    std::string error;
    CHECK(load(c, program().rom, error));
    const auto ports = c.ports();
    CHECK_EQ(ports.size(), 2u);
    const auto& inputs = ports[0].devices[0].inputs;
    CHECK_EQ(inputs.size(), 12u);
    CHECK(inputs[0].name == "B" && inputs[8].name == "A" && inputs[11].name == "R");
    CHECK(inputs[9].roles[0] == Role::X && inputs[1].roles[0] == Role::Y && inputs[10].roles[0] == Role::L);
    InputState st;
    st.values[8] = 1;   // A
    st.values[11] = 1;  // R
    c.set_input(1, st);
    CHECK_EQ(c.snes().cpu().pad(1).buttons, button::A | button::R);
    st = {};
    st.values[6] = st.values[7] = 1;  // Left + Right: neither
    st.values[4] = 1;                 // Up
    c.set_input(0, st);
    CHECK_EQ(c.snes().cpu().pad(0).buttons, button::Up);
  }

  // --- memory, save states, cheats ---
  {
    SnesConsole c;
    std::string error;
    CHECK(load(c, program().rom, error));
    auto regions = c.memory_regions();
    CHECK_EQ(regions.size(), 2u);
    CHECK(regions[0].id == "wram" && regions[0].size == 0x20000 && regions[0].mapped && regions[0].address == 0x7E0000);
    CHECK(regions[1].id == "sram" && regions[1].size == 0x2000 && regions[1].persistent && regions[1].file_ext == "srm");
    regions[1].data[5] = 0x99;
    CHECK_EQ(c.snes().read_a(0x700005, 0), 0x99);  // LoROM: banks $70-$7D
    SnesConsole no_battery;
    CHECK(load(no_battery, program(0x01).rom, error));
    CHECK(!no_battery.memory_regions()[1].persistent);

    for (int f = 0; f < 10; ++f) c.run_frame();
    c.snes().wram()[0x100] = 0x42;
    std::vector<u8> state;
    c.save_state(state);
    CHECK(!state.empty());
    for (int f = 0; f < 10; ++f) c.run_frame();
    c.snes().wram()[0x100] = 0;
    const u64 clock = c.snes().cpu().clock();
    CHECK(c.load_state(state));
    CHECK_EQ(c.snes().wram()[0x100], 0x42);
    CHECK(c.snes().cpu().clock() < clock);
    SnesConsole other;
    RomBuilder different = program();
    different.rom[0x10000] = 0x01;
    CHECK(load(other, different.rom, error));
    CHECK(!other.load_state(state));  // another game's state
    std::vector<u8> cut(state.begin(), state.begin() + static_cast<std::ptrdiff_t>(state.size() / 2));
    CHECK(!c.load_state(cut));
    CHECK_EQ(c.snes().wram()[0x100], 0x42);  // (unchanged by the failed load)

    // Read patches, also through the FastROM mirror.
    const u8 at8000 = c.snes().read_a(0x008000, 0);
    CHECK(c.set_read_patches({{0x008000, 0xEA, -1}, {0x008001, 0x11, 0x55}}));
    CHECK_EQ(c.snes().read_a(0x008000, 0), 0xEA);
    CHECK_EQ(c.snes().read_a(0x808000, 0), 0xEA);
    CHECK_EQ(c.snes().read_a(0x008001, 0), c.snes().cartridge().rom()[1]);  // compare does not match
    CHECK(c.set_read_patches({}));
    CHECK_EQ(c.snes().read_a(0x008000, 0), at8000);
  }

  // --- the region option, and the registry ---
  {
    SnesConsole c;
    CHECK(c.set_option("region", 2));
    CHECK(!c.set_option("region", 3));
    CHECK(c.options()[0].value == 2 && c.options()[0].needs_reload);
    std::string error;
    CHECK(load(c, program().rom, error));
    CHECK(c.snes().region() == Region::Pal);
    CHECK(std::abs(c.frame_rate() - 50.007) < 0.001);
    c.run_frame();
    CHECK_EQ(c.video().height, 224);

    CoreRegistry registry;
    frontend::register_cores(registry);
    const std::vector<u8> rom = program().rom;
    const CoreEntry* e = registry.detect(rom.data(), rom.size(), "Some Game (USA).sfc", error);
    CHECK(e && e->info.id == "snes");
    e = registry.detect(rom.data(), rom.size(), "game.SMC", error);
    CHECK(e && e->info.id == "snes");
    CHECK(e && e->header_size(rom.data(), rom.size()) == 0);
    CHECK(e && e->header_size(rom.data(), rom.size() + 512) == 512);
  }

  return test_exit_code("snes_console_test");
}
