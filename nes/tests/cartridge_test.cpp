// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <fstream>
#include <iterator>

#include "common/tests/test_util.h"
#include "nes/core/cartridge.h"
#include "nes/core/mapper.h"
#include "nes/core/nes.h"
#include "nes/tests/rom_builder.h"

using namespace emu;
using namespace emu::nes;

namespace {

std::vector<u8> header(u8 prg, u8 chr, u8 f6, u8 f7, size_t body) {
  std::vector<u8> v = {'N', 'E', 'S', 0x1A, prg, chr, f6, f7, 0, 0, 0, 0, 0, 0, 0, 0};
  v.resize(16 + body, 0);
  return v;
}

bool parse(const std::vector<u8>& d, RomHeader& h, std::string& err) {
  return parse_ines_header(d.data(), d.size(), h, err);
}

}  // namespace

int main(int argc, char** argv) {
  RomHeader h;
  std::string err;

  // --- rejection paths ---
  CHECK(!parse({'N', 'E', 'S'}, h, err));
  CHECK(!parse(header(1, 1, 0, 0, 16384 + 8192 - 1), h, err));  // truncated by one byte
  CHECK(err.find("truncated") != std::string::npos);
  auto bad_magic = header(1, 1, 0, 0, 16384 + 8192);
  bad_magic[3] = 0x1B;
  CHECK(!parse(bad_magic, h, err));
  CHECK(!parse(header(0, 1, 0, 0, 8192), h, err));  // no PRG ROM

  // --- iNES 1 ---
  CHECK(parse(header(2, 1, 0x01 | 0x02 | 0x10, 0x00, 32768 + 8192), h, err));
  CHECK(!h.nes2);
  CHECK_EQ(h.prg_rom_size, 32768);
  CHECK_EQ(h.chr_rom_size, 8192);
  CHECK_EQ(h.mapper, 1);
  CHECK(h.mirroring == Mirroring::Vertical);
  CHECK(h.battery);
  CHECK_EQ(h.prg_nvram_size, 8192);  // battery => the 8 KB assumption is non-volatile
  CHECK_EQ(h.chr_ram_size, 0);

  CHECK(parse(header(1, 0, 0x08, 0x40, 16384), h, err));  // CHR RAM, four-screen, mapper 0x40
  CHECK(h.mirroring == Mirroring::FourScreen);
  CHECK_EQ(h.mapper, 0x40);
  CHECK_EQ(h.chr_ram_size, 8192);

  {  // junk in bytes 12-15 ("DiskDude!"): upper mapper nibble must be ignored
    auto d = header(1, 1, 0x10, 0x40, 16384 + 8192);
    d[12] = 'D';
    CHECK(parse(d, h, err));
    CHECK_EQ(h.mapper, 1);
  }
  {  // trainer adds 512 bytes before PRG
    auto d = header(1, 1, 0x04, 0, 512 + 16384 + 8192 - 1);
    CHECK(!parse(d, h, err));
    d.push_back(0);
    CHECK(parse(d, h, err));
    CHECK(h.trainer);
  }

  // --- NES 2.0 ---
  {
    auto d = header(1, 1, 0x10, 0x08 | 0x20, 16384 + 8192);
    d[8] = 0x31;   // submapper 3, mapper bits 8-11 = 1  -> mapper 0x121
    d[10] = 0x71;  // PRG RAM 128 B shift 1, NVRAM shift 7
    d[11] = 0x09;  // CHR RAM shift 9
    CHECK(parse(d, h, err));
    CHECK(h.nes2);
    CHECK_EQ(h.mapper, 0x121 | 0x20);
    CHECK_EQ(h.submapper, 3);
    CHECK_EQ(h.prg_ram_size, 128);
    CHECK_EQ(h.prg_nvram_size, 8192);
    CHECK_EQ(h.chr_ram_size, 32768);
    d = header(0, 1, 0, 0x08, 8192);
    d[4] = 0x03;
    d[9] = 0x01;  // PRG = 0x103 banks of 16 KB
    CHECK(!parse(d, h, err));  // file far too small
    CHECK(err.find("truncated") != std::string::npos);
  }

  // --- full load through the mapper layer ---
  {
    auto rom = test::make_nrom({0xEA});
    auto cart = Cartridge::load(rom.data(), rom.size(), err);
    CHECK(cart != nullptr);
    if (cart) {
      u8 v = 0;
      CHECK(cart->mapper().cpu_peek(0x8000, v));
      CHECK_EQ(v, 0xEA);
      CHECK(cart->mapper().cpu_peek(0xC000, v));  // 16 KB PRG mirrors into $C000
      CHECK_EQ(v, 0xEA);
      CHECK(!cart->mapper().cpu_peek(0x5000, v));  // unmapped
      cart->mapper().cpu_write(0x6000, 0x5A);      // PRG RAM
      CHECK(cart->mapper().cpu_peek(0x6000, v));
      CHECK_EQ(v, 0x5A);
    }
  }
  {  // unsupported mapper is a clean error, not a crash
    auto rom = test::make_nrom({0xEA});
    rom[6] = 0xF0;
    CHECK(Cartridge::load(rom.data(), rom.size(), err) == nullptr);
    CHECK(err.find("mapper 15") != std::string::npos);
  }

  // --- the real nestest.nes, if the path is supplied (Milestone 1 exit criterion) ---
  if (argc > 1) {
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<u8> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(parse(d, h, err));
    CHECK(!h.nes2);
    CHECK_EQ(h.prg_rom_size, 16384);
    CHECK_EQ(h.chr_rom_size, 8192);
    CHECK_EQ(h.mapper, 0);
    CHECK(h.mirroring == Mirroring::Horizontal);
    CHECK(!h.battery);
  }
  // --- memory regions through the Console interface ---
  {
    std::string load_err;
    auto find = [](std::vector<MemoryRegion> v, const std::string& id) {
      for (auto& r : v)
        if (r.id == id) return r;
      return MemoryRegion{};
    };
    Nes plain;
    auto rom = test::make_nrom({0xEA});
    CHECK(plain.load(rom.data(), rom.size(), load_err));
    MemoryRegion ram = find(plain.memory_regions(), "ram");
    CHECK_EQ(ram.size, 0x800u);
    CHECK(ram.mapped && ram.address == 0 && !ram.persistent);
    plain.bus().write(0x0123, 0x5A);
    CHECK_EQ(ram.data[0x123], 0x5A);                    // a live view of the machine
    MemoryRegion prg = find(plain.memory_regions(), "prg_ram");
    CHECK_EQ(prg.size, 8192u);                          // RAM, but no battery: not kept in a file
    CHECK(!prg.persistent);
    CHECK(persistent_regions(plain).empty());

    Nes nes;
    rom[6] |= 0x02;                                     // battery bit
    CHECK(nes.load(rom.data(), rom.size(), load_err));
    const auto saves = persistent_regions(nes);
    CHECK_EQ(saves.size(), 1u);
    if (!saves.empty()) {
      CHECK(saves[0].id == "prg_ram" && saves[0].file_ext == "sav");
      CHECK(saves[0].mapped && saves[0].address == 0x6000);
      nes.bus().write(0x6005, 0x42);
      CHECK_EQ(saves[0].data[5], 0x42);                 // the game's writes land in it
      saves[0].data[7] = 0x77;                          // and a restored save is what the game reads
      CHECK_EQ(nes.bus().read(0x6007), 0x77);
    }

    // Options: the MMC3 revision (at the next load), and the sprite limit (at once).
    const auto opts = nes.options();
    CHECK_EQ(opts.size(), 2u);
    if (opts.size() == 2) {
      CHECK(opts[1].id == "sprite_limit" && opts[1].value == 0 && !opts[1].needs_reload);
      CHECK(nes.set_option("sprite_limit", 1) && !nes.bus().ppu().sprite_limit() && nes.options()[1].value == 1);
      CHECK(nes.set_option("sprite_limit", 0) && nes.bus().ppu().sprite_limit());
      CHECK(!nes.set_option("sprite_limit", 2));
    }
    if (!opts.empty()) {
      CHECK(opts[0].id == "mmc3_irq" && opts[0].value == 0 && opts[0].needs_reload);
      CHECK_EQ(opts[0].choices.size(), 2u);
    }
    CHECK(nes.set_option("mmc3_irq", 1));
    CHECK(nes.mapper_options().mmc3_old_irq);
    CHECK_EQ(nes.options()[0].value, 1);
    CHECK(!nes.set_option("mmc3_irq", 2));
    CHECK(!nes.set_option("nope", 0));

    // Ports: two standard controllers, inputs in shift-register order.
    const auto ports = nes.ports();
    CHECK_EQ(ports.size(), 2u);
    CHECK_EQ(ports[0].devices[0].inputs.size(), 8u);
    CHECK(ports[0].devices[0].inputs[0].name == "A" && ports[0].devices[0].inputs[7].name == "Right");
    InputState st;
    st.values[0] = 1;  // A
    st.values[6] = 1;  // Left
    nes.set_input(1, st);
    nes.bus().write(0x4016, 1);
    nes.bus().write(0x4016, 0);
    u8 got = 0;
    for (int i = 0; i < 8; ++i) got |= static_cast<u8>((nes.bus().read(0x4017) & 1) << i);
    CHECK_EQ(got, button::A | button::Left);
    CHECK(nes.system().id == "nes");
    CHECK(nes.frame_rate() > 60.09 && nes.frame_rate() < 60.11);
    const VideoFrame v = nes.video();
    CHECK(v.width == 256 && v.height == 240 && v.pitch == 256 && v.display_width == 256 && v.display_height == 240);
  }
  return test_exit_code("cartridge_test");
}
