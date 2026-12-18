// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/snes_console.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/archive.h"

namespace emu::snes {

namespace {

constexpr u32 kStateMagic = 0x53454E53;  // "SNES"
constexpr u32 kStateVersion = 1;

u32 crc32(const std::vector<u8>& data) {
  u32 crc = ~0u;
  for (u8 b : data) {
    crc ^= b;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

// The host's local time as seconds since 1970 (for a cartridge's clock: the
// core itself never reads the host's time).
s64 local_seconds_now() {
  const std::time_t now = std::time(nullptr);
  std::tm lt{};
#ifdef _WIN32
  localtime_s(&lt, &now);
#else
  localtime_r(&now, &lt);
#endif
  // Days from the civil date (Howard Hinnant's algorithm).
  const s64 y = s64(lt.tm_year) + 1900 - (lt.tm_mon < 2), m = lt.tm_mon + 1, d = lt.tm_mday;
  const s64 era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  const s64 doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const s64 days = era * 146097 + doe - 719468;
  return days * 86400 + lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
}

// The chip a cartridge needs (header $FFD6, and $FFBF for the custom ones).
std::string coprocessor_name(const Cartridge& c) {
  const u8 chip = c.chipset();
  switch (chip >> 4) {
    case 0x0: return "DSP";
    case 0x1: return "Super FX";
    case 0x2: return "OBC-1";
    case 0x3: return "SA-1";
    case 0x4: return "S-DD1";
    case 0x5: return "S-RTC";
    case 0xE: return "Super Game Boy or Satellaview";
    case 0xF: {
      const int at = c.header_offset() - 1;  // $FFBF
      const u8 sub = at >= 0 && at < static_cast<int>(c.rom().size()) ? c.rom()[static_cast<size_t>(at)] : 0xFF;
      switch (sub) {
        case 0x00: return "SPC7110";
        case 0x01: return "ST010/ST011";
        case 0x02: return "ST018";
        case 0x10: return "CX4";
        default: return "custom";
      }
    }
    default: return "extra";
  }
}

bool has_battery(const Cartridge& c) {
  // 2: ROM+RAM+battery; 5, 6: with a coprocessor; 9, A: also a clock
  // (Far East of Eden Zero's SPC7110 + RTC is $F9).
  const int kind = c.chipset() & 0x0F;
  return kind == 0x02 || kind == 0x05 || kind == 0x06 || kind == 0x09 || kind == 0x0A;
}

}  // namespace

SnesConsole::SnesConsole() : snes_(std::make_unique<Snes>()) {
  resampler_.configure(Snes::sample_rate(), kOutputHz);
}

const SystemInfo& SnesConsole::system() const {
  // 256 pixels in the time 292 square pixels would take (NTSC): 8:7, as the NES.
  static const SystemInfo info{"snes", "Super Nintendo Entertainment System", {"sfc", "smc"}, 8.0 / 7.0};
  return info;
}

bool SnesConsole::load(const u8* data, size_t size, std::string& error) {
  std::vector<u8> rom(data, data + size);
  int probe_dsp = 0;
  bool probe_cx4 = false;
  int probe_st = 0;
  {
    Cartridge probe;  // (look before replacing the running game)
    if (!probe.load(rom, error)) return false;
    probe_dsp = probe.dsp_number();
    probe_cx4 = probe.cx4();
    probe_st = probe.st_number();
    if (probe.has_coprocessor() && !probe.super_fx() && !probe.nec_dsp() && !probe.sa1() && !probe.sdd1() &&
        !probe.spc7110() && !probe.obc1() && !probe.cx4() &&
        !probe.st01x()) {  // (Super FX M20, DSP-1-4 M21, SA-1 M22, S-DD1 M23, SPC7110 M24, OBC-1 M25, CX4 M26, ST010/011 M27)
      error = "this game needs the " + coprocessor_name(probe) + " chip of its cartridge, which Nukora does not run yet";
      return false;
    }
  }
  auto fresh = std::make_unique<Snes>();
  if (probe_dsp || probe_cx4 || probe_st) {  // the chip's firmware, from the player's firmware folder
    const int n = probe_dsp;
    std::vector<std::string> names;
    if (probe_cx4) names = {"cx4.rom"};
    else if (probe_st) names = {"st0" + std::to_string(probe_st) + ".rom"};
    else if (n == 1) names = {"dsp1b.rom", "dsp1.rom"};
    else names = {"dsp" + std::to_string(n) + ".rom"};
    std::vector<u8> fw;
    for (const std::string& name : names) {
      auto utf8 = [](const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
      std::ifstream f(utf8(firmware_dir_) / utf8(name), std::ios::binary);
      if (f) {
        fw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        break;
      }
    }
    if (fw.empty()) {
      error = std::string(probe_cx4  ? "this game needs the CX4 chip's data ROM: put cx4.rom (3 KiB)"
                          : probe_st ? "this game needs the ST0" + std::to_string(probe_st) + " chip's firmware: put " + names[0] + " (52 KiB)"
                                     : "this game needs the DSP-" + std::to_string(n) + " chip's firmware: put " + names[0] + " (8 KiB)") +
              " in " +
              (firmware_dir_.empty() ? std::string("the firmware folder") : firmware_dir_);
      return false;
    }
    fresh->set_dsp_firmware(std::move(fw));
  }
  std::optional<Region> region;
  if (region_choice_ == 1) region = Region::Ntsc;
  if (region_choice_ == 2) region = Region::Pal;
  if (!fresh->load(rom, error, region)) return false;
  snes_ = std::move(fresh);
  if (snes_->spc7110() && snes_->spc7110()->has_rtc()) snes_->spc7110()->set_time(fixed_clock_ ? clock_time_ : local_seconds_now());
  rom_hash_ = crc32(snes_->cartridge().rom());
  loaded_ = true;
  resampler_.clear();
  return true;
}

void SnesConsole::reset() {
  if (loaded_) snes_->reset();
}

void SnesConsole::run_frame() {
  if (!loaded_) return;
  snes_->run_frame();
  const auto& a = snes_->audio();
  resampler_.push(a.data(), a.size() / 2);
}

double SnesConsole::frame_rate() const {
  // Master clocks per frame: 262 lines of 1364, less 4 on every other frame
  // (NTSC's short line); PAL: 312 lines of 1364.
  if (snes_->region() == Region::Pal) return Cpu::master_clock_hz(Region::Pal) / (1364.0 * 312);
  return Cpu::master_clock_hz(Region::Ntsc) / (1364.0 * 262 - 2);
}

VideoFrame SnesConsole::video() const {
  const Ppu& p = snes_->ppu();
  return {p.frame(), p.frame_width(), p.frame_height(), p.frame_width(), 256, p.frame_lines()};
}

std::vector<PortDesc> SnesConsole::ports() const {
  // In JOY1's bit order (bit 15 first).
  const DeviceDesc pad{"snes_pad",
                       "Standard controller",
                       {{"B", false, {Role::B}},
                        {"Y", false, {Role::Y}},
                        {"Select", false, {Role::Select}},
                        {"Start", false, {Role::Start}},
                        {"Up", false, {Role::Up}},
                        {"Down", false, {Role::Down}},
                        {"Left", false, {Role::Left}},
                        {"Right", false, {Role::Right}},
                        {"A", false, {Role::A}},
                        {"X", false, {Role::X}},
                        {"L", false, {Role::L, Role::L2}},
                        {"R", false, {Role::R, Role::R2}}}};
  return {{"Port 1", {pad}}, {"Port 2", {pad}}};
}

void SnesConsole::set_input(int port, const InputState& state) {
  if (port < 0 || port > 1) return;
  u16 mask = 0;
  for (int i = 0; i < 12; ++i)
    if (state.button(i)) mask |= static_cast<u16>(0x8000 >> i);
  // (A real pad cannot press opposite directions at once; some games crash if it does.)
  if ((mask & button::Left) && (mask & button::Right)) mask &= static_cast<u16>(~(button::Left | button::Right));
  if ((mask & button::Up) && (mask & button::Down)) mask &= static_cast<u16>(~(button::Up | button::Down));
  snes_->cpu().pad(port).buttons = mask;
}

void SnesConsole::save_state(std::vector<u8>& out) {
  out.clear();
  if (!loaded_) return;
  Archive ar(out, Archive::Mode::Save);
  u32 magic = kStateMagic, version = kStateVersion, hash = rom_hash_;
  ar.io(magic);
  ar.io(version);
  ar.io(hash);
  snes_->serialize(ar);
}

bool SnesConsole::restore(const std::vector<u8>& in) {
  std::vector<u8> copy = in;
  Archive ar(copy, Archive::Mode::Load);
  u32 magic = 0, version = 0, hash = 0;
  ar.io(magic);
  ar.io(version);
  ar.io(hash);
  if (!ar.ok() || magic != kStateMagic || version != kStateVersion || hash != rom_hash_) return false;
  snes_->serialize(ar);
  return ar.ok() && ar.remaining() == 0;
}

bool SnesConsole::load_state(const std::vector<u8>& in) {
  if (!loaded_) return false;
  std::vector<u8> backup;
  save_state(backup);
  if (restore(in)) {
    resampler_.clear();
    return true;
  }
  restore(backup);
  return false;
}

std::vector<MemoryRegion> SnesConsole::memory_regions() {
  std::vector<MemoryRegion> out;
  if (!loaded_) return out;
  out.push_back({"wram", "Work RAM", snes_->wram().data(), snes_->wram().size(), false, "", true, 0x7E0000});
  auto& sram = snes_->cartridge().sram();
  if (Spc7110* chip = snes_->spc7110(); chip && chip->has_rtc())  // (Far East of Eden Zero's clock)
    out.push_back({"rtc", "Real-time clock", chip->rtc().file(), EpsonRtc::kFileSize, true, "rtc", false, 0});
  if (Upd7725* dsp = snes_->dsp_chip(); dsp && dsp->is_upd96050())  // (the ST010/ST011's own RAM: battery-backed)
    out.push_back({"dsp_ram", "DSP data RAM (battery)", dsp->data_ram_bytes(), Upd7725::kDataRamBytes, true,
                   sram.empty() ? "srm" : "dsp", true, 0x680000});
  if (!sram.empty()) {
    const bool battery = has_battery(snes_->cartridge());
    out.push_back({"sram", battery ? "Cartridge RAM (battery)" : "Cartridge RAM", sram.data(), sram.size(), battery,
                   battery ? "srm" : "", false, 0});
  }
  return out;
}

bool SnesConsole::set_read_patches(const std::vector<ReadPatch>& patches) {
  std::vector<Snes::ReadPatch> p;
  for (const ReadPatch& r : patches) p.push_back({r.address & 0xFFFFFF, r.value, r.compare});
  snes_->set_read_patches(std::move(p));
  return true;
}

std::vector<OptionDesc> SnesConsole::options() const {
  return {{"region", "Region", {"Auto (from the game)", "NTSC (60 Hz)", "PAL (50 Hz)"}, region_choice_, true}};
}

bool SnesConsole::set_option(const std::string& id, int choice) {
  if (id == "region" && choice >= 0 && choice <= 2) {
    region_choice_ = choice;
    return true;
  }
  return false;
}

}  // namespace emu::snes
