// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <array>
#include <vector>

#include "common/archive.h"
#include "common/types.h"

namespace emu::snes {

// The CX4 (Mega Man X2, X3): Capcom's Hitachi HG51B169, a 24-bit DSP at
// 20 MHz that runs its program from the cartridge's ROM (fetched into two
// 256-instruction cache pages), with a 1024-word data ROM inside the chip
// (cx4.rom, the player's), 3 KiB of data RAM, 16 general registers, a 48-bit
// multiplier, an 8-deep call stack, DMA, and a bus port for the cartridge's
// memory. Low-level emulation: the game's own CX4 code runs here.
//
// The SNES's side ($00-$3F/$80-$BF): $6000-$6BFF the data RAM; $7F40-$7F5F
// I/O (DMA, cache, wait states, IRQ, start, suspend, status), $7F60-$7F7F
// the vectors (the SNES's, while the chip has the bus), $7F80-$7FAF the
// registers. LoROM ROM; battery RAM at $70-$77 (the cartridge's).
//
// Behaviour after bsnes (byuu's HG51B, from Overload's and others' work);
// Nukora's own code. Timing: one instruction a clock plus branch, bus and wait
// states; the SNES's reads of ROM while the chip has the bus are not held
// off (only the vectors switch).
class Cx4 {
 public:
  Cx4(const std::vector<u8>& rom, std::vector<u8>& ram) : rom_(rom), ram_(ram) {}

  void set_data_rom(const std::vector<u8>& firmware);  // 3072 bytes
  bool has_data_rom() const { return data_rom_loaded_; }

  void power();
  void reset();  // (the clock goes on)

  // The SNES's side. read/write: $6000-$7FFF of banks $00-$3F/$80-$BF.
  u8 read(u16 a, u8 open_bus);
  void write(u16 a, u8 data);
  // The SNES's reads of the ROM ($00-$3F/$80-$BF:8000+, $C0-$FF): while the
  // chip has the bus (cache, DMA, bus port), open bus, except $00/$80:FFC0-
  // FFFF, which read its I/O ($7F40-$7F7F: the vectors it gives the SNES).
  bool rom_blocked() const { return busy(); }
  u8 blocked_rom_read(u32 addr, u8 open_bus);

  void run_until(u64 master);
  bool irq() const { return irq_line_; }  // (the cartridge's IRQ line to the SNES)
  u64 clock() const { return clock_; }

  void serialize(Archive& ar);

  // (for tests)
  u32 gpr(int n) const { return r_.gpr[n & 15]; }
  bool halted() const { return io_.halt; }
  std::array<u8, 0xC00>& data_ram() { return data_ram_; }

 private:
  // the chip's bus (cache, DMA, the bus port): the cartridge
  bool is_rom(u32 address) const { return (address & 0x408000) == 0x008000 || (address & 0xC00000) == 0xC00000; }
  bool is_ram(u32 address) const { return (address & 0xF88000) == 0x700000; }  // $70-$77:0000-7FFF
  u32 wait(u32 address) const;
  u8 bus_read(u32 address);
  void bus_write(u32 address, u8 data);
  u8 io_read(u16 a);
  void io_write(u16 a, u8 data);

  void step(u32 clocks);
  void execute();
  void advance();
  bool cache();
  void dma();
  void halt();
  bool running() const { return io_.cache.enable || io_.dma.enable || io_.bus.pending || !io_.halt; }
  bool busy() const { return io_.cache.enable || io_.dma.enable || io_.bus.pending; }

  u32 read_register(u8 address);
  void write_register(u8 address, u32 data);
  void push();
  void pull();
  u32 add(u32 x, u32 y);
  u32 sub(u32 x, u32 y);
  u32 logic(u32 v);  // sets N, Z
  u32 shifted_a(u32 shift) const;

  const std::vector<u8>& rom_;
  std::vector<u8>& ram_;
  std::array<u32, 1024> data_rom_{};
  bool data_rom_loaded_ = false;
  std::array<u8, 0xC00> data_ram_{};
  u16 program_ram_[2][256] = {};

  struct Registers {
    u16 pb = 0;  // program bank (15 bits)
    u8 pc = 0;
    bool n = false, z = false, c = false, v = false, i = false;
    u32 a = 0;  // 24 bits
    u16 p = 0;  // page (15 bits)
    u8 pad0[2] = {};  // (explicit gaps: no padding in a save state, see Archive::io)
    u64 mul = 0;  // 48 bits
    u32 mdr = 0, rom = 0, ram = 0, mar = 0, dpr = 0;
    u32 gpr[16] = {};
    u8 pad1[4] = {};
  } r_;
  struct Io {
    bool lock = false, halt = true, irq = false, rom = true;
    u8 vector[32] = {};
    u8 wait_rom = 3, wait_ram = 3;
    struct {
      bool enable = false;
      u8 duration = 0;
    } suspend;
    struct {
      bool enable = false;
      u8 page = 0;
      bool preload = false;  // ($7F48: load this page whatever it holds)
      bool lock[2] = {};
      u8 pad0[3] = {};
      u32 address[2] = {0xFFFFFFFF, 0xFFFFFFFF};
      u32 base = 0;
      u16 pb = 0;
      u8 pc = 0;
      u8 pad1 = 0;
    } cache;
    struct {
      bool enable = false;
      u8 pad0[3] = {};
      u32 source = 0, target = 0;
      u16 length = 0;
      u8 pad1[2] = {};
    } dma;
    struct {
      bool enable = false, reading = false, writing = false;
      u8 pending = 0;
      u32 address = 0;
    } bus;
  } io_;
  u32 stack_[8] = {};
  bool irq_line_ = false;  // set by HALT (IRQs enabled), cleared by $7F51 = 1 only
  u64 clock_ = 0;       // master clocks (the SNES's time)
  u64 fraction_ = 0;    // the 20 MHz clock in master-clock units (x 20000000)
};

}  // namespace emu::snes
